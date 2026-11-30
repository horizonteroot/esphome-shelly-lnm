#include "lnm.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "esphome/components/network/util.h"

#include <cerrno>
#include <fcntl.h>
#include <lwip/inet.h>
#include <lwip/sockets.h>

namespace esphome::lnm {

static const char *const TAG = "lnm";
// Retry joining the group until it succeeds
static constexpr uint32_t RETRY_MS = 5000;
// Warn about another protocol version at most every 10 min
static constexpr uint32_t VERSION_WARNING_MS = 600000;

void LNMReceiver::setup() {
  this->fd_ = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (this->fd_ < 0) {
    ESP_LOGE(TAG, "Cannot create the UDP socket: errno %d", errno);
    this->mark_failed();
    return;
  }
  int one = 1;
  ::setsockopt(this->fd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  struct sockaddr_in addr {};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(this->port_);
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  if (::bind(this->fd_, (struct sockaddr *) &addr, sizeof(addr)) != 0) {
    ESP_LOGE(TAG, "Cannot listen on port %u: errno %d", this->port_, errno);
    ::close(this->fd_);
    this->fd_ = -1;
    this->mark_failed();
    return;
  }
  // Never blocks the loop: without data, recvfrom returns at once
  const int flags = ::fcntl(this->fd_, F_GETFL, 0);
  ::fcntl(this->fd_, F_SETFL, flags | O_NONBLOCK);
}

void LNMReceiver::join_() {
  struct ip_mreq mreq {};
  mreq.imr_multiaddr.s_addr = ::inet_addr(this->group_.c_str());
  mreq.imr_interface.s_addr = htonl(INADDR_ANY);
  if (::setsockopt(this->fd_, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) == 0 || errno == EADDRINUSE) {
    this->joined_ = true;
    ESP_LOGI(TAG, "Joined group %s:%u", this->group_.c_str(), this->port_);
  } else {
    ESP_LOGW(TAG, "Cannot join group %s: errno %d (retrying)", this->group_.c_str(), errno);
  }
}

void LNMReceiver::leave_() {
  if (this->joined_) {
    struct ip_mreq mreq {};
    mreq.imr_multiaddr.s_addr = ::inet_addr(this->group_.c_str());
    mreq.imr_interface.s_addr = htonl(INADDR_ANY);
    ::setsockopt(this->fd_, IPPROTO_IP, IP_DROP_MEMBERSHIP, &mreq, sizeof(mreq));  // may fail without network: harmless
    this->joined_ = false;
    ESP_LOGD(TAG, "Left group %s", this->group_.c_str());
  }
}

void LNMReceiver::loop() {
  if (this->fd_ < 0)
    return;
  const uint32_t now = millis();
  const bool connected = network::is_connected();
  if (!connected && this->joined_) {
    this->leave_();  // rejoin when WiFi comes back
  } else if (!this->enabled_ && this->joined_) {
    this->leave_();
  } else if (this->enabled_ && connected && !this->joined_ &&
             (this->last_try_ms_ == 0 || now - this->last_try_ms_ >= RETRY_MS)) {
    this->last_try_ms_ = now ? now : 1;
    this->join_();
  }
  // Always drain the socket (also when disabled) so old packets do not pile up.
  // At most 8 packets per loop, so the rest of the loop is not delayed.
  for (int i = 0; i < 8; i++) {
    const ssize_t len = ::recvfrom(this->fd_, this->buf_, sizeof(this->buf_), 0, nullptr, nullptr);
    if (len <= 0)
      break;
    if (this->enabled_)
      this->handle_(this->buf_, (size_t) len);
  }
}

void LNMReceiver::handle_(const uint8_t *data, size_t len) {
  if (len > MAX_DATAGRAM || len < HEADER_LEN || data[0] != 'S' || data[1] != 'L') {
    this->rejected_++;
    ESP_LOGV(TAG, "%u-byte packet without an LNM header: dropped", (unsigned) len);
    return;
  }
  const uint8_t version = data[2];
  const uint8_t type = data[3];
  const size_t payload_len = data[4] | (data[5] << 8);
  const size_t meta_len = data[6] | (data[7] << 8);
  if (version != PROTOCOL_VERSION) {
    this->other_version_++;
    const uint32_t now = millis();
    if (!this->version_warned_ || now - this->last_version_warning_ms_ >= VERSION_WARNING_MS) {
      this->version_warned_ = true;
      this->last_version_warning_ms_ = now;
      ESP_LOGW(TAG, "LNM message with protocol version %u (expected %u): ignored. "
                    "Use HTTP reading until the firmware is updated",
               version, PROTOCOL_VERSION);
    }
    return;
  }
  if (type != PAYLOAD_STATUS || payload_len == 0 || HEADER_LEN + payload_len + meta_len != len) {
    this->rejected_++;
    ESP_LOGD(TAG, "LNM message dropped: type %u, %u-byte JSON, %u-byte meta, %u-byte packet", type,
             (unsigned) payload_len, (unsigned) meta_len, (unsigned) len);
    return;
  }
  this->valid_++;
  this->callback_.call(std::string((const char *) data + HEADER_LEN, payload_len));
}

void LNMReceiver::dump_config() {
  ESP_LOGCONFIG(TAG,
                "LNM receiver:\n"
                "  Group: %s:%u\n"
                "  Receive only (never sends or accepts commands)",
                this->group_.c_str(), this->port_);
}

}  // namespace esphome::lnm
