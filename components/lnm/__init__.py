"""Minimal Shelly LNM (Local Network Messaging) receiver over UDP multicast.

Receive only: it never sends anything to the group, so it cannot command any Shelly.
It validates the 12-byte binary header and passes the JSON of each message to "on_message".

ESPHome's "udp" component is not used because it drops packets longer than 508 bytes, and the
"switch:0" status of a Shelly Pro 1PM is already about 580 bytes.
"""

from esphome import automation
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_PORT, CONF_TRIGGER_ID

DEPENDENCIES = ["network"]
CODEOWNERS = ["@horizonteroot"]

CONF_GROUP = "group"
CONF_ON_MESSAGE = "on_message"
CONF_ENABLED = "enabled"

lnm_ns = cg.esphome_ns.namespace("lnm")
LNMReceiver = lnm_ns.class_("LNMReceiver", cg.Component)
MessageTrigger = lnm_ns.class_(
    "MessageTrigger", automation.Trigger.template(cg.std_string)
)


def _multicast(value):
    value = cv.ipv4address(value)
    if not value.is_multicast:
        raise cv.Invalid(f"{value} is not a multicast address (224.0.0.0/4)")
    return value


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(LNMReceiver),
            cv.Optional(CONF_GROUP, default="239.255.0.1"): _multicast,
            cv.Optional(CONF_PORT, default=3333): cv.port,
            cv.Optional(CONF_ENABLED, default=True): cv.boolean,
            cv.Optional(CONF_ON_MESSAGE): automation.validate_automation(
                {cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(MessageTrigger)}
            ),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.only_on_esp32,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_group(str(config[CONF_GROUP])))
    cg.add(var.set_port(config[CONF_PORT]))
    cg.add(var.set_enabled(config[CONF_ENABLED]))
    for conf in config.get(CONF_ON_MESSAGE, []):
        trigger = cg.new_Pvariable(conf[CONF_TRIGGER_ID], var)
        await automation.build_automation(trigger, [(cg.std_string, "payload")], conf)
