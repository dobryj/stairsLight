import esphome.codegen as cg
from esphome.components import output
import esphome.config_validation as cv
from esphome.const import CONF_CHANNEL, CONF_ID

from . import PCA9685Output, pca9685_ns

DEPENDENCIES = ["pca9685_manual"]

PCA9685Channel = pca9685_ns.class_("PCA9685Channel", output.FloatOutput)
CONF_PCA9685_ID = "pca9685_id"
CONF_PHASE = "phase"


def validate_manual_phase(config):
    """When the parent PCA9685 uses phase_balancer: manual, every channel
    must explicitly declare its phase offset."""
    # We cannot easily access the parent config here at channel-validation time,
    # so the per-channel phase is Optional but the C++ side will log an error
    # at runtime if manual mode is active and phase was not set.
    # The real cross-object validation is done in the parent __init__.py
    # via a finalise validator registered there.
    return config


CONFIG_SCHEMA = output.FLOAT_OUTPUT_SCHEMA.extend(
    {
        cv.Required(CONF_ID): cv.declare_id(PCA9685Channel),
        cv.GenerateID(CONF_PCA9685_ID): cv.use_id(PCA9685Output),
        cv.Required(CONF_CHANNEL): cv.int_range(min=0, max=15),
        cv.Optional(CONF_PHASE): cv.int_range(min=0, max=4095),
    }
)


async def to_code(config):
    paren = await cg.get_variable(config[CONF_PCA9685_ID])
    var = cg.new_Pvariable(config[CONF_ID])
    cg.add(var.set_channel(config[CONF_CHANNEL]))
    if CONF_PHASE in config:
        cg.add(var.set_manual_phase(config[CONF_PHASE]))
    # register_output first: it applies `inverted`, which register_channel needs
    # to pick the correct initial (logical OFF) duty.
    await output.register_output(var, config)
    cg.add(paren.register_channel(var))
