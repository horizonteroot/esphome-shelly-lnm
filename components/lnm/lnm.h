#pragma once
// Minimal Shelly LNM receiver over UDP multicast (receive only). See __init__.py.
#include <cstdint>
#include <string>
#include "esphome/core/automation.h"
#include "esphome/core/component.h"

namespace esphome::lnm {

// 12-byte header, little-endian: "SL", version, type, JSON length, meta length, reserved
static constexpr size_t HEADER_LEN = 12;
static constexpr uint8_t PROTOCOL_VERSION = 0;
static constexpr uint8_t PAYLOAD_STATUS = 1;
// An unfragmented datagram with a 1500-byte MTU
static constexpr size_t MAX_DATAGRAM = 1472;

class LNMReceiver : public Component {
 public:
  void set_group(const std::string &group) { this->group_ = group; }
  void set_port(uint16_t port) { this->port_ = port; }
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

  /// Only when enabled does it join the group and deliver messages
  void set_enabled(bool enabled) { this->enabled_ = enabled; }
  bool is_enabled() const { return this->enabled_; }
  bool is_joined() const { return this->joined_; }

  void add_on_message_callback(std::function<void(const std::string &)> &&cb) {
    this->callback_.add(std::move(cb));
  }

  // Counters since boot
  uint32_t valid_count() const { return this->valid_; }
  uint32_t rejected_count() const { return this->rejected_; }
  uint32_t other_version_count() const { return this->other_version_; }

 protected:
  void join_();
  void leave_();
  void handle_(const uint8_t *data, size_t len);

  std::string group_{"239.255.0.1"};
  uint16_t port_{3333};
  int fd_{-1};
  bool enabled_{false};
  bool joined_{false};
  uint32_t last_try_ms_{0};
  uint32_t last_version_warning_ms_{0};
  bool version_warned_{false};
  uint32_t valid_{0};
  uint32_t rejected_{0};
  uint32_t other_version_{0};
  uint8_t buf_[MAX_DATAGRAM + 1];
  CallbackManager<void(const std::string &)> callback_;
};

class MessageTrigger : public Trigger<std::string> {
 public:
  explicit MessageTrigger(LNMReceiver *parent) {
    parent->add_on_message_callback([this](const std::string &payload) { this->trigger(payload); });
  }
};

}  // namespace esphome::lnm
