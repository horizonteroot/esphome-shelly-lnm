# esphome-shelly-lnm

A minimal [ESPHome](https://esphome.io) external component that receives [Shelly LNM (Local Network Messaging)](https://shelly-api-docs.shelly.cloud/gen2/General/LocalNetworkMessaging) messages over UDP multicast. With it, an ESP32 can read a Shelly Gen2+ (power, voltage, current, relay state...) as soon as it changes, without polling it over HTTP and without MQTT or Home Assistant in between.

> ⚠️ **The Shelly LNM API is a preview.** Shelly states that the API "is subject to change" and that the binary wire protocol "is not yet stable and may change in future firmware updates". This component checks the protocol version and ignores messages it doesn't understand, with a warning in the log. Keep a fallback, for example an HTTP poll, for anything that matters.

## What it does

- Joins a multicast group (default `239.255.0.1:3333`) and **only listens**. It never sends anything, so it cannot command any Shelly.
- Validates the 12-byte LNM header: magic `SL`, protocol version 0, payload type 1 (status/event), and a payload length that matches the datagram. Other packets are dropped. Another protocol version is logged as a warning, at most every 10 minutes.
- Passes the JSON payload of every valid message to `on_message` as `std::string payload`. It doesn't parse the JSON: you choose which device and component to read.
- Uses its own non-blocking lwIP socket with a 1472-byte buffer. ESPHome's `udp` component also joins multicast groups, but it drops packets longer than 508 bytes. The `switch:0` status of a Shelly Pro 1PM is already about 580 bytes.
- Rejoins the group after a WiFi reconnection.

ESP32 only (ESP-IDF or Arduino). Tested with ESPHome 2026.11.0 and a Shelly Pro 1PM on firmware 2.1.1.

## Minimal example

Read the power of `switch:0` of one Shelly:

```yaml
external_components:
  - source: github://horizonteroot/esphome-shelly-lnm@v1.0.0
    components: [lnm]

json:   # for json::parse_json in the lambda

sensor:
  - platform: template
    id: shelly_power
    name: "Shelly power"
    unit_of_measurement: W
    device_class: power
    state_class: measurement
    accuracy_decimals: 1

lnm:
  group: 239.255.0.1   # default
  port: 3333           # default
  on_message:
    - lambda: |-
        json::parse_json(payload, [](JsonObject root) -> bool {
          // Several Shellies can share the group: keep only yours (its Shelly.GetDeviceInfo "id")
          if (strcmp(root["device"] | "", "shellypro1pm-aabbccddeeff") != 0) return false;
          // Each message carries only the components that changed, each with its full status
          JsonObject sw = root["status"]["switch:0"];
          if (sw.isNull() || sw["apower"].isNull()) return false;
          id(shelly_power).publish_state(sw["apower"].as<float>());
          return true;
        });
```

A message looks like this, after the 12-byte header:

```json
{"device":"shellypro1pm-aabbccddeeff","ts":1796047935.12,"status":{"switch:0":{"id":0,"output":true,"apower":1532.4,"voltage":231.2,"current":6.627,...}}}
```

## Options

| Option | Default | Meaning |
| --- | --- | --- |
| `group` | `239.255.0.1` | Multicast group (must be in 224.0.0.0/4; Shelly recommends 239.255.x.y) |
| `port` | `3333` | UDP port |
| `enabled` | `true` | Start receiving at boot. Change it at runtime with `id(my_lnm).set_enabled(true/false)`: when disabled it leaves the group and drops what arrives |
| `on_message` | | Automation with `payload` (`std::string`, the JSON) for each valid message |

From a lambda you can also read `valid_count()`, `rejected_count()`, `other_version_count()` and `is_joined()`.

## Setting up the Shelly

LNM needs firmware 2.x with LNM (Gen2 still in production, Gen3, Gen4). Create an instance and tell it to send the switch status. `LNM.Create` only accepts the address; the rest goes in `LNM.SetConfig`:

```sh
SHELLY=192.168.1.101
curl -s -X POST http://$SHELLY/rpc -d '{"id":1,"method":"LNM.Create","params":{"id":200,"config":{"addr":"239.255.0.1:3333"}}}'
curl -s -X POST http://$SHELLY/rpc -d '{"id":2,"method":"LNM.SetConfig","params":{"id":200,"config":{"rpc_enable":false,"rx":{"enable":false},"tx":{"enable":true,"components":["switch:0"]}}}}'
curl -s "http://$SHELLY/rpc/LNM.GetStatus?id=200"   # tx_msgs should grow
```

Keep `rpc_enable` off unless you need it: with it on, any device on the group can send RPC calls to that instance. A Pro 1PM sends `switch:0` about once per second, even when the power doesn't change.

## Network notes

- Multicast doesn't cross VLANs or routed subnets: the ESP32 and the Shelly must be on the same network. The Shelly rejects unicast addresses.
- With IGMP snooping and no IGMP querier on the network, some switches and access points stop forwarding the group after a few minutes. If messages stop, enable an IGMP querier or turn snooping off.
- Delivery is fire-and-forget: an occasional lost message is normal.

## License

[MIT](LICENSE)
