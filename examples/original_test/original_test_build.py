# 仅为 original_test 生成带 I2C 等待超时的 Wire 副本，以及 SensorLib v0.4.1 构建期修复副本，不修改原库。
Import("env")
from pathlib import Path
import re

project = Path(env.subst("$PROJECT_DIR"))
output = Path(env.subst("$BUILD_DIR")) / "wire_timeout"
output.mkdir(parents=True, exist_ok=True)
framework = Path(env.PioPlatform().get_package_dir("framework-arduinoadafruitnrf52"))
original = framework / "libraries" / "Wire" / "Wire_nRF52.cpp"
source = original.read_text(encoding="utf-8")

helper = r"""
namespace {
constexpr uint32_t kWireEventTimeoutMs = 250;

// 超时后停用当前 TWIM，结束 DMA 对缓冲区的访问；不自动重试或刷屏。
// 后续事务在外设停用时直接失败，调用 Wire.begin() 可重新开启。
static void WireAbortTimedOutTransfer(NRF_TWIM_Type *bus)
{
  bus->ENABLE = (TWIM_ENABLE_ENABLE_Disabled << TWIM_ENABLE_ENABLE_Pos);
  __DSB();
  bus->EVENTS_TXSTARTED = 0;
  bus->EVENTS_RXSTARTED = 0;
  bus->EVENTS_LASTTX = 0;
  bus->EVENTS_LASTRX = 0;
  bus->EVENTS_STOPPED = 0;
  bus->EVENTS_SUSPENDED = 0;
  bus->EVENTS_ERROR = 0;
  bus->ERRORSRC = bus->ERRORSRC;
}

// 使用已有系统时基，不创建任务、不启用调试计数器，避免影响休眠配置。
static bool WireWaitEvent(NRF_TWIM_Type *bus, volatile uint32_t *event, bool allow_error)
{
  const uint32_t started = millis();
  while (!*event && !(allow_error && bus->EVENTS_ERROR)) {
    if ((uint32_t)(millis() - started) >= kWireEventTimeoutMs) {
      WireAbortTimedOutTransfer(bus);
      return false;
    }
  }
  return true;
}
} // namespace

"""
anchor = "static volatile uint32_t* pincfg_reg(uint32_t pin)"
assert source.count(anchor) == 1, "Wire source layout changed"
source = source.replace(anchor, helper + anchor, 1)
rx_start = source.index("uint8_t TwoWire::requestFrom(uint8_t address, size_t quantity, bool stopBit)")
tx_start = source.index("uint8_t TwoWire::endTransmission(bool stopBit)")
rx_end = source.index("uint8_t TwoWire::requestFrom(uint8_t address, size_t quantity)", rx_start)
tx_end = source.index("uint8_t TwoWire::endTransmission()", tx_start)
rx, tx = source[rx_start:rx_end], source[tx_start:tx_end]
pattern = r"while\(!_p_twim->EVENTS_(\w+)( && !_p_twim->EVENTS_ERROR)?\);"
def bounded(piece, return_value):
    def replace(match):
        allow_error = "true" if match[2] else "false"
        return ("if (!WireWaitEvent(_p_twim, &_p_twim->EVENTS_" + match[1] +
                ", " + allow_error + ")) return " + str(return_value) + ";")
    result, count = re.subn(pattern, replace, piece)
    assert count == 4, "Expected four hardware event waits per direction"
    return result
new_rx = bounded(rx, 0)
new_tx = bounded(tx, 5)
assert new_rx.count("  rxBuffer.clear();") == 1
new_rx = new_rx.replace("  rxBuffer.clear();", "  rxBuffer.clear();\n  if (_p_twim->ENABLE != (TWIM_ENABLE_ENABLE_Enabled << TWIM_ENABLE_ENABLE_Pos)) return 0;", 1)
assert new_tx.count("  transmissionBegun = false ;") == 1
new_tx = new_tx.replace("  transmissionBegun = false ;", "  transmissionBegun = false ;\n  if (_p_twim->ENABLE != (TWIM_ENABLE_ENABLE_Enabled << TWIM_ENABLE_ENABLE_Pos)) return 5;", 1)
source = source.replace(rx, new_rx, 1).replace(tx, new_tx, 1)
assert not re.search(r"while\s*\(\s*!_p_twim->EVENTS_", source), "Unbounded Wire hardware wait remains"
wire_copy = output / "Wire_nRF52_timeout.cpp"
wire_copy.write_text(source, encoding="utf-8")

# 为 SensorLib v0.4.1 生成构建期修复头文件副本，不改动子模块源码。
sensorlib_src = project / "libraries" / "SensorLib-0.4.1" / "src"
sensorlib_patch = Path(env.subst("$BUILD_DIR")) / "sensorlib_patch"
sensorlib_patch.mkdir(parents=True, exist_ok=True)

qmi_orig = sensorlib_src / "SensorQMI8658.hpp"
qmc_orig = sensorlib_src / "SensorQMC6309.hpp"
assert qmi_orig.is_file() and qmc_orig.is_file(), "Expected SensorLib v0.4.1 flat headers"

# 1) QMI8658: 软复位后等待 2ms 再轮询 RST_RESULT，避免芯片复位窗口期首次读取 NACK。
qmi_src = qmi_orig.read_text(encoding="utf-8")
qmi_reset_target = "        comm->writeRegister(QMI8658_REG_RESET, QMI8658_REG_RESET_DEFAULT);\n"
qmi_reset_repl = (
    "        comm->writeRegister(QMI8658_REG_RESET, QMI8658_REG_RESET_DEFAULT);\n"
    "        hal->delay(2);\n"
)
assert qmi_src.count(qmi_reset_target) == 1, "QMI8658 reset layout changed"
qmi_src = qmi_src.replace(qmi_reset_target, qmi_reset_repl, 1)
(sensorlib_patch / "SensorQMI8658.hpp").write_text(qmi_src, encoding="utf-8")

# 2) QMC6309: 修复软复位清理重试、补充 QMC6309H (0xA5) ID 支持、增强 ID 读取重试并检查默认配置返回。
qmc_src = qmc_orig.read_text(encoding="utf-8")
qmc_reset_target = """    bool reset() override
    {
        if (updateBits(REG_0x0B_CMD2, 0x80, 0x80) < 0) {
            log_e("Failed to set soft reset");
            return false;
        }
        hal->delay(10);
        if (updateBits(REG_0x0B_CMD2, 0x80, 0x00) < 0) {
            log_e("Failed to clear soft reset");
            return false;
        }
        return true;
    }"""
qmc_reset_repl = """    bool reset() override
    {
        if (updateBits(REG_0x0B_CMD2, 0x80, 0x80) < 0) {
            log_e("Failed to set soft reset");
            return false;
        }
        hal->delay(12);
        bool cleared = false;
        for (uint8_t retry = 0; retry < 3; ++retry) {
            if (updateBits(REG_0x0B_CMD2, 0x80, 0x00) >= 0) {
                cleared = true;
                break;
            }
            hal->delay(3);
        }
        if (!cleared) {
            log_e("Failed to clear soft reset");
            return false;
        }
        hal->delay(5);
        for (uint8_t retry = 0; retry < 10; ++retry) {
            int status = readReg(REG_0x09_STAT);
            if (status >= 0 && isBitSet(status, 4) && isBitSet(status, 3)) {
                return true;
            }
            hal->delay(2);
        }
        return true;
    }"""
assert qmc_src.count(qmc_reset_target) == 1, "QMC6309 reset layout changed"
qmc_src = qmc_src.replace(qmc_reset_target, qmc_reset_repl, 1)

qmc_id_target = "    static constexpr uint8_t QMC6309_CHIP_ID = 0x90;\n"
qmc_id_repl = (
    "    static constexpr uint8_t QMC6309_CHIP_ID = 0x90;\n"
    "    static constexpr uint8_t QMC6309H_CHIP_ID = 0xA5;\n"
)
assert qmc_src.count(qmc_id_target) == 1, "QMC6309 ID constant layout changed"
qmc_src = qmc_src.replace(qmc_id_target, qmc_id_repl, 1)

qmc_init_target = """    bool initImpl(uint8_t param) override
    {
        reset();

        hal->delay(20);

        _info.uid = readReg(REG_0x00_CHIP_ID);
        _info.manufacturer = "QSTMagnetic";
        _info.type = SensorType::MAGNETOMETER;
        _info.model = "QMC6309";
        _info.i2c_address = _addr;
        _info.version = 1;  // Set a default version


        // Set default configuration
        configMagnetometer(OperationMode::SUSPEND,
                           MagFullScaleRange::FS_8G,
                           50.0f,
                           MagOverSampleRatio::OSR_8);

        _config.mode = OperationMode::SUSPEND;
        _config.range = 8.0f;
        _config.sample_rate = 50.0f;
        _config.latency = 0;
        _config.type = SensorType::MAGNETOMETER;

        if (_info.uid != QMC6309_CHIP_ID) {
            log_e("Unsupported chip ID");
            return false;
        }

        return true;
    }"""
qmc_init_repl = """    bool initImpl(uint8_t param) override
    {
        (void)param;
        if (!reset()) {
            hal->delay(10);
            if (!reset()) {
                return false;
            }
        }

        hal->delay(20);

        int id = -1;
        for (uint8_t retry = 0; retry < 5; ++retry) {
            id = readReg(REG_0x00_CHIP_ID);
            if (id == QMC6309_CHIP_ID || id == QMC6309H_CHIP_ID) {
                break;
            }
            hal->delay(5);
        }
        _info.uid = (id >= 0) ? static_cast<uint8_t>(id) : 0xFF;
        _info.manufacturer = "QSTMagnetic";
        _info.type = SensorType::MAGNETOMETER;
        _info.model = (_info.uid == QMC6309H_CHIP_ID) ? "QMC6309H" : "QMC6309";
        _info.i2c_address = _addr;
        _info.version = 1;  // Set a default version

        if (_info.uid != QMC6309_CHIP_ID && _info.uid != QMC6309H_CHIP_ID) {
            log_e("Unsupported chip ID: 0x%02X", _info.uid);
            return false;
        }

        // Set default configuration
        if (!configMagnetometer(OperationMode::SUSPEND,
                                MagFullScaleRange::FS_8G,
                                50.0f,
                                MagOverSampleRatio::OSR_8)) {
            return false;
        }

        _config.mode = OperationMode::SUSPEND;
        _config.range = 8.0f;
        _config.sample_rate = 50.0f;
        _config.latency = 0;
        _config.type = SensorType::MAGNETOMETER;

        return true;
    }"""
assert qmc_src.count(qmc_init_target) == 1, "QMC6309 initImpl layout changed"
qmc_src = qmc_src.replace(qmc_init_target, qmc_init_repl, 1)
(sensorlib_patch / "SensorQMC6309.hpp").write_text(qmc_src, encoding="utf-8")

env.Prepend(CCFLAGS=["-I" + str(sensorlib_patch)])

# 只替换 Wire 编译单元；应用使用 sensorlib_patch 与 Wire 副本，不修改原始库文件。
def wire_middleware(env, node):
    if Path(node.srcnode().get_abspath()).name == "Wire_nRF52.cpp":
        return env.File(str(wire_copy))
    return node

env.AddBuildMiddleware(wire_middleware)
