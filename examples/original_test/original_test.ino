/*
 * @Description: T-Impulse Plus 工厂测试
 * @Author: LILYGO_L
 * @Date: 2024-12-06 14:37:43
 * @LastEditTime: 2026-12-23 17:58:00
 * @License: GPL 3.0
 */

#include <SPI.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "pin_config.h"
#include "Display_Fonts.h"
#include <bluefruit.h>
#include "Adafruit_SPIFlash.h"
#include "zd25_flash_config.h"
#include "ICM20948_WE.h"
#include "RadioLib.h"
#include "cpp_bus_driver_library.h"
#include "wiring.h"
#include <math.h>

// SensorLib 和 cpp_bus_driver 都提供 C++11 的 make_unique 兼容实现。
// 仅在本文件中隔离 SensorLib 头文件的名称，避免修改第三方库源码。
#define make_unique sensorlib_make_unique
#include "SensorQMI8658.hpp"
#include "SensorQMC6309.hpp"
#undef make_unique

#define SOFTWARE_NAME "original_test"
#define SOFTWARE_LASTEDITTIME "202612231758"
#define BOARD_VERSION "v1.0"

#define MAX_UART_RX_BUFFER_SIZE 1024

#ifndef LORA_FREQ_MHZ
#define LORA_FREQ_MHZ 923.0
#endif

enum class System_Window
{
    HOME = 0,
    FLASH_TEST,
    BATTERY_TEST,
    IMU_TEST,
    GPS_TEST,
    LORA_TEST,

    END,
};

static const uint32_t Local_MAC[2] =
    {
        NRF_FICR->DEVICEID[0],
        NRF_FICR->DEVICEID[1],
};

struct BLE_Uart_Operator
{
    using state = enum {
        UNCONNECTED, // not connected
        CONNECTED,   // connected already
    };

    struct
    {
        bool state_flag = state::UNCONNECTED;
        char device_name[32] = {'\0'};
    } connection;

    struct
    {
        uint8_t receive_data[100] = {'\0'};
    } transmission;

    bool initialization_flag = false;
};

struct System_Operator
{
    size_t time = 0;

    uint8_t sleep_count = 0;

    struct
    {
        bool screen = false;
        bool flash = false;
        bool imu = false;
        bool lora = false;

    } init_flag;
};

struct SX1262_Operator
{
    using state = enum {
        UNCONNECTED, // not connected
        CONNECTED,   // connected already
        CONNECTING,  // connecting
    };

    using mode = enum {
        LORA, // lora mode
        FSK,  // fsk mode
    };

    struct
    {
        float value = LORA_FREQ_MHZ;
        bool change_flag = false;
    } frequency;
    struct
    {
        float value = 125.0;
        bool change_flag = false;
    } bandwidth;
    struct
    {
        uint8_t value = 12;
        bool change_flag = false;
    } spreading_factor;
    struct
    {
        uint8_t value = 8;
        bool change_flag = false;
    } coding_rate;
    struct
    {
        uint8_t value = 0xAB;
        bool change_flag = false;
    } sync_word;
    struct
    {
        int8_t value = 22;
        bool change_flag = false;
    } output_power;
    struct
    {
        float value = 140;
        bool change_flag = false;
    } current_limit;
    struct
    {
        int16_t value = 16;
        bool change_flag = false;
    } preamble_length;
    struct
    {
        bool value = false;
        bool change_flag = false;
    } crc;

    struct
    {

        uint32_t mac[2] = {0};
        uint32_t send_data = 0;
        uint32_t receive_data = 0;
        uint8_t connection_flag = state::UNCONNECTED;
        bool send_flag = false;
        uint8_t error_count = 11;
    } device_1;

    uint8_t current_mode = mode::LORA;

    volatile bool operation_flag = false;
    bool initialization_flag = false;
    bool mode_change_flag = false;

    uint8_t send_package[16] = {'M', 'A', 'C', ':',
                                (uint8_t)(Local_MAC[1] >> 24), (uint8_t)(Local_MAC[1] >> 16),
                                (uint8_t)(Local_MAC[1] >> 8), (uint8_t)(Local_MAC[1]),
                                (uint8_t)(Local_MAC[0] >> 24), (uint8_t)(Local_MAC[0] >> 16),
                                (uint8_t)(Local_MAC[0] >> 8), (uint8_t)Local_MAC[0],
                                0, 0, 0, 0};

    float receive_rssi = 0;
    float receive_snr = 0;
};

struct Button_Triggered_Operator
{
    using gesture = enum {
        NOT_ACTIVE,   // not active
        SINGLE_CLICK, // single click
        DOUBLE_CLICK, // double click
        LONG_PRESS,   // long press
    };
    const uint32_t button_number = TTP223_KEY;

    bool trigger_level = LOW;

    size_t cycletime_1 = 0;
    size_t cycletime_2 = 0;

    uint8_t current_state = gesture::NOT_ACTIVE;
    bool trigger_start_flag = false;
    bool trigger_flag = false;
    bool timing_flag = false;
    int8_t paragraph_triggered_level = -1;
    uint8_t high_triggered_count = 0;
    uint8_t low_triggered_count = 0;
    uint8_t paragraph_triggered_count = 0;

    volatile bool Interrupt_Flag = false;
};

uint8_t Current_Window_Count = 0;
System_Window Current_Window = System_Window::HOME;

bool Battery_Control_Switch = false;

size_t CycleTime = 0;
size_t CycleTime_2 = 0;

bool Gps_Positioning_Flag = false;
size_t Gps_Positioning_Time = 0;

auto Uart_Rx_Buffer = std::make_unique<uint8_t[]>(MAX_UART_RX_BUFFER_SIZE);
size_t Uart_Rx_Count = 0;

/* UART Serivce: 6E400001-B5A3-F393-E0A9-E50E24DCCA9E
 * UART RXD    : 6E400002-B5A3-F393-E0A9-E50E24DCCA9E
 * UART TXD    : 6E400003-B5A3-F393-E0A9-E50E24DCCA9E
 */

// BLE Service
BLEDfu bledfu;   // OTA DFU service
BLEDis bledis;   // device information
BLEUart bleuart; // uart over ble

BLE_Uart_Operator BLE_Uart_Op;
System_Operator System_Op;
Button_Triggered_Operator Button_Triggered_OP;

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire1, SCREEN_RST);

// // SPI
// SPIClass Custom_SPI(NRF_SPIM3, ZD25WQ32C_MISO, ZD25WQ32C_SCLK, ZD25WQ32C_MOSI);
// Adafruit_FlashTransport_SPI flashTransport(ZD25WQ32C_CS, Custom_SPI);

// QSPI
Adafruit_FlashTransport_QSPI flashTransport(ZD25WQ32C_SCLK, ZD25WQ32C_CS,
                                            ZD25WQ32C_IO0, ZD25WQ32C_IO1,
                                            ZD25WQ32C_IO2, ZD25WQ32C_IO3);

Adafruit_SPIFlash flash(&flashTransport);
static uint32_t Flash_Direct_JedecID = 0xFFFFFF;
static uint32_t Flash_Direct_SizeKB = 0;

/* There are several ways to create your ICM20948 object:
 * ICM20948_WE myIMU = ICM20948_WE()              -> uses Wire / I2C Address = 0x68
 * ICM20948_WE myIMU = ICM20948_WE(ICM20948_ADDR) -> uses Wire / ICM20948_ADDR
 * ICM20948_WE myIMU = ICM20948_WE(&wire2)        -> uses the TwoWire object wire2 / ICM20948_ADDR
 * ICM20948_WE myIMU = ICM20948_WE(&wire2, ICM20948_ADDR) -> all together
 * ICM20948_WE myIMU = ICM20948_WE(CS_PIN, spi);  -> uses SPI, spi is just a flag, see SPI example
 * ICM20948_WE myIMU = ICM20948_WE(&SPI, CS_PIN, spi);  -> uses SPI / passes the SPI object, spi is just a flag, see SPI example
 */
ICM20948_WE myIMU = ICM20948_WE(&Wire, ICM20948_ADDRESS);
SensorQMI8658 qmi8658;
SensorQMC6309 qmc6309;
enum class ImuKind { kNone, kIcm20948, kQmi8658Qmc6309 };
ImuKind Imu_Kind = ImuKind::kNone;

void log_printf(const char *fmt, ...);

// 只发送 I2C 地址并检查应答，不写入寄存器，也不使用驱动初始化来判断模块型号。
static uint8_t ProbeImuI2cStatus(uint8_t address)
{
    Wire.beginTransmission(address);
    return Wire.endTransmission();
}

static bool ReadImuReg8(uint8_t address, uint8_t reg, bool stop_before_read,
                        uint8_t &value, uint8_t &tx_err, uint8_t &rx_count)
{
    value = 0xFF;
    Wire.beginTransmission(address);
    Wire.write(reg);
    tx_err = Wire.endTransmission(stop_before_read);
    if (tx_err != 0)
    {
        rx_count = 0;
        return false;
    }
    rx_count = Wire.requestFrom(address, static_cast<uint8_t>(1));
    if (rx_count != 1 || Wire.available() < 1)
    {
        return false;
    }
    value = static_cast<uint8_t>(Wire.read());
    return true;
}

static bool WriteImuReg8(uint8_t address, uint8_t reg, uint8_t value, uint8_t &tx_err)
{
    Wire.beginTransmission(address);
    Wire.write(reg);
    Wire.write(value);
    tx_err = Wire.endTransmission();
    return tx_err == 0;
}

static void LogQmi8658Diagnostics(const char *stage)
{
    const uint8_t probe_err = ProbeImuI2cStatus(QMI8658_ADDRESS);
    uint8_t whoami = 0xFF, whoami_tx = 0xFF, whoami_rx = 0;
    uint8_t rev = 0xFF, rev_tx = 0xFF, rev_rx = 0;
    uint8_t rst = 0xFF, rst_tx = 0xFF, rst_rx = 0;
    const bool ok_whoami = ReadImuReg8(QMI8658_ADDRESS, 0x00, true, whoami, whoami_tx, whoami_rx);
    const bool ok_rev = ReadImuReg8(QMI8658_ADDRESS, 0x01, true, rev, rev_tx, rev_rx);
    const bool ok_rst = ReadImuReg8(QMI8658_ADDRESS, 0x2F, true, rst, rst_tx, rst_rx);
    log_printf("[QMI8658][%s] probe_err=%u WHOAMI=%02X(ok=%d,tx=%u,rx=%u) REV=%02X(ok=%d,tx=%u,rx=%u) RST_RES=%02X(ok=%d,tx=%u,rx=%u)\n",
               stage, probe_err,
               whoami, static_cast<int>(ok_whoami), whoami_tx, whoami_rx,
               rev, static_cast<int>(ok_rev), rev_tx, rev_rx,
               rst, static_cast<int>(ok_rst), rst_tx, rst_rx);
}

static void LogQmc6309Diagnostics(const char *stage)
{
    const uint8_t probe_err = ProbeImuI2cStatus(QMC6309_ADDRESS);
    uint8_t id_stop = 0xFF, id_stop_tx = 0xFF, id_stop_rx = 0;
    uint8_t id_rs = 0xFF, id_rs_tx = 0xFF, id_rs_rx = 0;
    uint8_t stat = 0xFF, stat_tx = 0xFF, stat_rx = 0;
    uint8_t cmd1 = 0xFF, cmd1_tx = 0xFF, cmd1_rx = 0;
    uint8_t cmd2 = 0xFF, cmd2_tx = 0xFF, cmd2_rx = 0;

    const bool ok_id_stop = ReadImuReg8(QMC6309_ADDRESS, 0x00, true, id_stop, id_stop_tx, id_stop_rx);
    const bool ok_id_rs = ReadImuReg8(QMC6309_ADDRESS, 0x00, false, id_rs, id_rs_tx, id_rs_rx);
    const bool ok_stat = ReadImuReg8(QMC6309_ADDRESS, 0x09, true, stat, stat_tx, stat_rx);
    const bool ok_cmd1 = ReadImuReg8(QMC6309_ADDRESS, 0x0A, true, cmd1, cmd1_tx, cmd1_rx);
    const bool ok_cmd2 = ReadImuReg8(QMC6309_ADDRESS, 0x0B, true, cmd2, cmd2_tx, cmd2_rx);

    log_printf("[QMC6309][%s] probe_err=%u ID(stop1)=%02X(ok=%d,tx=%u,rx=%u) ID(stop0)=%02X(ok=%d,tx=%u,rx=%u)\n",
               stage, probe_err,
               id_stop, static_cast<int>(ok_id_stop), id_stop_tx, id_stop_rx,
               id_rs, static_cast<int>(ok_id_rs), id_rs_tx, id_rs_rx);
    log_printf("[QMC6309][%s] REG09(STAT)=%02X(ok=%d,tx=%u,rx=%u,NVM_LOAD=%d,NVM_RDY=%d,DRDY=%d) REG0A=%02X(ok=%d) REG0B=%02X(ok=%d) drv_uid=0x%02X\n",
               stage,
               stat, static_cast<int>(ok_stat), stat_tx, stat_rx,
               ok_stat ? ((stat >> 4) & 0x01) : -1,
               ok_stat ? ((stat >> 3) & 0x01) : -1,
               ok_stat ? (stat & 0x01) : -1,
               cmd1, static_cast<int>(ok_cmd1),
               cmd2, static_cast<int>(ok_cmd2),
               qmc6309.getChipID());
}

static bool SoftResetQmc6309Raw(const char *stage)
{
    uint8_t set_err = 0xFF;
    uint8_t clr_err = 0xFF;
    const bool set_ok = WriteImuReg8(QMC6309_ADDRESS, 0x0B, 0x80, set_err);
    delay(15);
    const bool clr_ok = WriteImuReg8(QMC6309_ADDRESS, 0x0B, 0x00, clr_err);
    delay(20);

    bool nvm_ok = false;
    uint8_t last_stat = 0xFF;
    uint8_t stat_tx = 0xFF, stat_rx = 0;
    for (uint8_t i = 0; i < 15; ++i)
    {
        if (ReadImuReg8(QMC6309_ADDRESS, 0x09, true, last_stat, stat_tx, stat_rx) &&
            (last_stat & 0x18) == 0x18)
        {
            nvm_ok = true;
            break;
        }
        delay(2);
    }
    log_printf("[QMC6309][%s] raw_soft_reset set_ok=%d(err=%u) clr_ok=%d(err=%u) nvm_ok=%d last_stat=0x%02X\n",
               stage,
               static_cast<int>(set_ok), set_err,
               static_cast<int>(clr_ok), clr_err,
               static_cast<int>(nvm_ok), last_stat);
    return set_ok && clr_ok;
}

// 仅搜索本板两种 IMU 模块使用的地址，避免对其他 I2C 器件进行无关探测。
// 优先检测 QMI8658 + QMC6309；两个地址均应答才选择新模块。
// 地址应答只用于选择驱动，后续仍需由对应驱动完成芯片校验和配置。
static ImuKind DetectImuByI2cAddress(const char *stage)
{
    const uint8_t qmi_err = ProbeImuI2cStatus(QMI8658_ADDRESS);
    const uint8_t qmc_err = ProbeImuI2cStatus(QMC6309_ADDRESS);
    const uint8_t icm_err = ProbeImuI2cStatus(ICM20948_ADDRESS);
    log_printf("[IMU][%s] probe 0x6A(QMI)=%u 0x7C(QMC)=%u 0x68(ICM)=%u\n",
               stage, qmi_err, qmc_err, icm_err);
    if (qmi_err == 0 && qmc_err == 0)
    {
        return ImuKind::kQmi8658Qmc6309;
    }
    if (icm_err == 0)
    {
        return ImuKind::kIcm20948;
    }
    return ImuKind::kNone;
}

bool InitQmi8658Qmc6309(const char *stage)
{
    bool qmi_ok = qmi8658.begin(Wire, QMI8658_ADDRESS, QMI8658_SDA, QMI8658_SCL);
    if (!qmi_ok)
    {
        log_printf("QMI8658 init fail [%s, attempt=1]\n", stage);
        LogQmi8658Diagnostics(stage);
        delay(20);
        Wire.setPins(QMI8658_SDA, QMI8658_SCL);
        Wire.begin();
        qmi_ok = qmi8658.begin(Wire, QMI8658_ADDRESS, QMI8658_SDA, QMI8658_SCL);
    }
    if (!qmi_ok)
    {
        log_printf("QMI8658 init fail [%s, attempt=2]\n", stage);
        LogQmi8658Diagnostics(stage);
        return false;
    }

    bool qmc_ok = qmc6309.begin(Wire, QMC6309_ADDRESS, QMC6309_SDA, QMC6309_SCL);
    if (!qmc_ok)
    {
        log_printf("QMC6309 init fail at address: 0x%02X [%s, attempt=1]\n",
                   QMC6309_ADDRESS, stage);
        LogQmc6309Diagnostics(stage);
        SoftResetQmc6309Raw(stage);
        Wire.setPins(QMC6309_SDA, QMC6309_SCL);
        Wire.begin();
        qmc_ok = qmc6309.begin(Wire, QMC6309_ADDRESS, QMC6309_SDA, QMC6309_SCL);
    }
    if (!qmc_ok)
    {
        log_printf("QMC6309 init fail at address: 0x%02X [%s, attempt=2]\n",
                   QMC6309_ADDRESS, stage);
        LogQmc6309Diagnostics(stage);
        return false;
    }

    const bool qmi_acc_cfg = qmi8658.configAccelerometer(SensorQMI8658::ACC_RANGE_2G,
                                                         SensorQMI8658::ACC_ODR_125Hz,
                                                         SensorQMI8658::LPF_MODE_3);
    const bool qmi_gyr_cfg = qmi8658.configGyroscope(SensorQMI8658::GYR_RANGE_256DPS,
                                                     SensorQMI8658::GYR_ODR_112_1Hz,
                                                     SensorQMI8658::LPF_MODE_3);
    const bool qmi_sync_cfg = qmi8658.disableSyncSampleMode();
    const bool qmc_mode_cfg = qmc6309.setOperationMode(OperationMode::CONTINUOUS_MEASUREMENT);
    const bool qmc_fs_cfg = qmc6309.setFullScaleRange(MagFullScaleRange::FS_32G);
    const bool qmc_osr_cfg = qmc6309.setOversamplingRate(MagOverSampleRatio::OSR_8);
    const bool qmc_lpf_cfg = qmc6309.setLowPassFilter(MagLowPassFilter::LPF_8);
    const bool qmc_sr_cfg = qmc6309.setSetResetMode(SensorQMC6309::MagSetResetMode::SET_AND_RESET_ON);
    if (!qmi_acc_cfg || !qmi_gyr_cfg || !qmi_sync_cfg ||
        !qmc_mode_cfg || !qmc_fs_cfg || !qmc_osr_cfg || !qmc_lpf_cfg || !qmc_sr_cfg)
    {
        log_printf("QMI8658/QMC6309 configuration fail [%s] (acc=%d gyr=%d sync=%d mode=%d fs=%d osr=%d lpf=%d sr=%d)\n",
                   stage,
                   static_cast<int>(qmi_acc_cfg), static_cast<int>(qmi_gyr_cfg),
                   static_cast<int>(qmi_sync_cfg), static_cast<int>(qmc_mode_cfg),
                   static_cast<int>(qmc_fs_cfg), static_cast<int>(qmc_osr_cfg),
                   static_cast<int>(qmc_lpf_cfg), static_cast<int>(qmc_sr_cfg));
        LogQmc6309Diagnostics(stage);
        return false;
    }
    if (!qmi8658.enableAccelerometer() || !qmi8658.enableGyroscope())
    {
        log_printf("QMI8658 enable fail [%s]\n", stage);
        return false;
    }
    Imu_Kind = ImuKind::kQmi8658Qmc6309;
    log_printf("QMI8658 + QMC6309 init successful [%s] (QMI whoAmI=0x%02X, QMC id=0x%02X)\n",
               stage, qmi8658.whoAmI(), qmc6309.getChipID());
    LogQmc6309Diagnostics(stage);
    return true;
}

// 启动与进入 IMU 页面共用同一识别流程，重新检测前清除上一次的模块状态。
static bool InitImuByI2cAddress(const char *stage)
{
    Imu_Kind = ImuKind::kNone;
    const ImuKind detected = DetectImuByI2cAddress(stage);
    if (detected == ImuKind::kQmi8658Qmc6309)
    {
        return InitQmi8658Qmc6309(stage);
    }
    if (detected == ImuKind::kIcm20948)
    {
        // 只在地址应答后初始化 ICM20948，不再将初始化失败作为新模块的判断条件。
        if (!myIMU.init())
        {
            log_printf("ICM20948 init fail [%s]\n", stage);
            return false;
        }
        myIMU.sleep(false);
        if (!myIMU.initMagnetometer())
        {
            log_printf("ICM20948 M init fail [%s]\n", stage);
            myIMU.sleep(true);
            return false;
        }
        Imu_Kind = ImuKind::kIcm20948;
        log_printf("ICM20948 init successful [%s]\n", stage);
        return true;
    }
    log_printf("[IMU][%s] no supported IMU responded on I2C\n", stage);
    return false;
}

void SleepQmi8658Qmc6309()
{
    qmi8658.disableAccelerometer();
    qmi8658.disableGyroscope();
    qmc6309.setOperationMode(OperationMode::SUSPEND);
}

bool ReadQmi8658Qmc6309(float &pitch, float &roll, float &yaw)
{
    if (!qmi8658.getDataReady())
    {
        return false;
    }

    IMUdata acceleration = {};
    IMUdata angular_velocity = {};
    if (!qmi8658.getAccelerometer(acceleration.x, acceleration.y, acceleration.z) ||
        !qmi8658.getGyroscope(angular_velocity.x, angular_velocity.y, angular_velocity.z))
    {
        return false;
    }

    pitch = atan2f(-acceleration.x,
                   sqrtf(acceleration.y * acceleration.y + acceleration.z * acceleration.z)) *
            (180.0f / PI);
    roll = atan2f(acceleration.y, acceleration.z) * (180.0f / PI);

    MagnetometerData magnetic = {};
    if (!qmc6309.readData(magnetic) || magnetic.overflow)
    {
        yaw = NAN;
    }
    else
    {
        yaw = atan2f(magnetic.magnetic_field.y, magnetic.magnetic_field.x) *
              (180.0f / PI);
    }
    return true;
}

SX1262_Operator SX1262_OP;

SPIClass Custom_SPI_3(NRF_SPIM3, SX1262_MISO, SX1262_SCLK, SX1262_MOSI);
SX1262 radio = new Module(SX1262_CS, SX1262_DIO1, SX1262_RST, SX1262_BUSY, Custom_SPI_3);

auto nrf52840_gnss = std::make_unique<cpp_bus_driver::GnssParser>();

auto sgm41562_i2c_bus = std::make_shared<cpp_bus_driver::HardwareI2c2>(
    SGM41562_SDA, SGM41562_SCL, &Wire);

auto sgm41562 = std::make_unique<cpp_bus_driver::Sgm41562xx>(
    sgm41562_i2c_bus, SGM41562_ADDRESS);

namespace {
constexpr uint8_t kSgmRegPowerOnCfg = 0x01;
constexpr uint8_t kSgmRegChargeCurrent = 0x02;
constexpr uint8_t kSgmRegChargeVoltage = 0x04;
constexpr uint8_t kSgmRegTimerWatchdog = 0x05;
constexpr uint8_t kSgmRegMiscControl = 0x06;
constexpr uint8_t kSgmRegSystemVoltage = 0x07;
constexpr uint8_t kSgmRegSystemStatus = 0x08;
constexpr uint8_t kSgmRegFaultShipping = 0x09;
constexpr uint8_t kSgmRegDeviceId = 0x0B;

constexpr uint8_t kSgmWatchdogMask = 0x60;
constexpr uint8_t kSgmShippingEnableMask = 0x20;
constexpr uint8_t kSgmShippingDelayMask = 0xC0;
constexpr uint8_t kSgmPgStatMask = 0x02;
} // namespace

static char Last_I2c1_Scan_Summary[24] = "none";

static void EnsureSgm41562I2cBus()
{
    Wire.setPins(SGM41562_SDA, SGM41562_SCL);
    Wire.begin();
    Wire.setClock(100000);
}

static void ScanI2c1Bus(const char *stage)
{
    Wire.end();
    pinMode(SGM41562_SDA, INPUT);
    pinMode(SGM41562_SCL, INPUT);
    delayMicroseconds(20);
    const int idle_sda = digitalRead(SGM41562_SDA);
    const int idle_scl = digitalRead(SGM41562_SCL);

    EnsureSgm41562I2cBus();

    char found_list[128] = {0};
    size_t found_len = 0;
    size_t summary_len = 0;
    uint16_t found_count = 0;
    uint16_t err2 = 0;
    uint16_t err4 = 0;
    uint16_t err5 = 0;
    uint16_t other_err = 0;
    bool aborted = false;

    Last_I2c1_Scan_Summary[0] = '\0';

    for (uint8_t addr = 0x01; addr <= 0x7F; ++addr)
    {
        Wire.beginTransmission(addr);
        const uint8_t err = Wire.endTransmission();
        if (err == 0)
        {
            ++found_count;
            if (found_len < sizeof(found_list) - 6)
            {
                const int n = snprintf(found_list + found_len,
                                       sizeof(found_list) - found_len,
                                       "%s0x%02X",
                                       found_count > 1 ? " " : "",
                                       addr);
                if (n > 0)
                {
                    found_len += static_cast<size_t>(n);
                }
            }
            if (found_count <= 3 && summary_len < sizeof(Last_I2c1_Scan_Summary) - 4)
            {
                const int n = snprintf(Last_I2c1_Scan_Summary + summary_len,
                                       sizeof(Last_I2c1_Scan_Summary) - summary_len,
                                       "%s%02X",
                                       found_count > 1 ? " " : "",
                                       addr);
                if (n > 0)
                {
                    summary_len += static_cast<size_t>(n);
                }
            }
        }
        else if (err == 2)
        {
            ++err2;
        }
        else if (err == 4)
        {
            ++err4;
        }
        else if (err == 5)
        {
            ++err5;
            EnsureSgm41562I2cBus();
            if (err5 >= 2)
            {
                aborted = true;
                break;
            }
        }
        else
        {
            ++other_err;
        }
    }

    if (found_count == 0)
    {
        snprintf(Last_I2c1_Scan_Summary,
                 sizeof(Last_I2c1_Scan_Summary),
                 aborted ? "timeout" : "none");
    }

    log_printf("[I2C1][%s] idle_no_pu(SDA=%d,SCL=%d) found=%u: %s (err2=%u err4=%u err5=%u other=%u%s)\n",
               stage,
               idle_sda,
               idle_scl,
               static_cast<unsigned int>(found_count),
               found_count > 0 ? found_list : "none",
               static_cast<unsigned int>(err2),
               static_cast<unsigned int>(err4),
               static_cast<unsigned int>(err5),
               static_cast<unsigned int>(other_err),
               aborted ? " ABORTED_TIMEOUT" : "");
}

static bool Sgm41562RawProbe(uint8_t &tx_status)
{
    Wire.beginTransmission(SGM41562_ADDRESS);
    tx_status = Wire.endTransmission();
    return tx_status == 0;
}

static bool Sgm41562RawReadReg(uint8_t reg, uint8_t &value)
{
    Wire.beginTransmission(SGM41562_ADDRESS);
    if (Wire.write(reg) != 1)
    {
        return false;
    }
    const uint8_t tx_status = Wire.endTransmission();
    if (tx_status != 0)
    {
        log_printf("[SGM41562] raw read reg 0x%02X tx_err=%u\n", reg, tx_status);
        return false;
    }
    if (Wire.requestFrom(static_cast<uint8_t>(SGM41562_ADDRESS), static_cast<size_t>(1)) != 1)
    {
        log_printf("[SGM41562] raw read reg 0x%02X requestFrom failed\n", reg);
        return false;
    }
    value = static_cast<uint8_t>(Wire.read());
    return true;
}

static bool Sgm41562RawWriteReg(uint8_t reg, uint8_t value)
{
    Wire.beginTransmission(SGM41562_ADDRESS);
    if (Wire.write(reg) != 1 || Wire.write(value) != 1)
    {
        return false;
    }
    const uint8_t tx_status = Wire.endTransmission();
    if (tx_status != 0)
    {
        log_printf("[SGM41562] raw write reg 0x%02X=0x%02X tx_err=%u\n", reg, value, tx_status);
        return false;
    }
    return true;
}

static bool Sgm41562RawUpdateBits(uint8_t reg, uint8_t mask, uint8_t target)
{
    uint8_t current = 0;
    if (!Sgm41562RawReadReg(reg, current))
    {
        return false;
    }
    const uint8_t next = static_cast<uint8_t>((current & ~mask) | (target & mask));
    return Sgm41562RawWriteReg(reg, next);
}

static void LogSgm41562Diagnostics(const char *stage)
{
    EnsureSgm41562I2cBus();
    uint8_t tx_status = 0xFF;
    const bool ack = Sgm41562RawProbe(tx_status);
    log_printf("[SGM41562][%s] chip_type=%s i2c_probe=%d (tx_err=%u, addr=0x%02X, SDA=%d, SCL=%d)\n",
               stage,
               cpp_bus_driver::Sgm41562xx::ChipTypeToString(sgm41562->GetChipType()),
               static_cast<int>(ack),
               tx_status,
               SGM41562_ADDRESS,
               SGM41562_SDA,
               SGM41562_SCL);
    if (!ack)
    {
        ScanI2c1Bus(stage);
        return;
    }

    uint8_t reg01 = 0, reg02 = 0, reg04 = 0, reg05 = 0;
    uint8_t reg06 = 0, reg07 = 0, reg08 = 0, reg09 = 0, reg0b = 0;
    const bool ok01 = Sgm41562RawReadReg(kSgmRegPowerOnCfg, reg01);
    const bool ok02 = Sgm41562RawReadReg(kSgmRegChargeCurrent, reg02);
    const bool ok04 = Sgm41562RawReadReg(kSgmRegChargeVoltage, reg04);
    const bool ok05 = Sgm41562RawReadReg(kSgmRegTimerWatchdog, reg05);
    const bool ok06 = Sgm41562RawReadReg(kSgmRegMiscControl, reg06);
    const bool ok07 = Sgm41562RawReadReg(kSgmRegSystemVoltage, reg07);
    const bool ok08 = Sgm41562RawReadReg(kSgmRegSystemStatus, reg08);
    const bool ok09 = Sgm41562RawReadReg(kSgmRegFaultShipping, reg09);
    const bool ok0b = Sgm41562RawReadReg(kSgmRegDeviceId, reg0b);

    log_printf("[SGM41562][%s] REG0B(ID)=%02X(%d) REG01=%02X(%d) REG02=%02X(%d) REG04=%02X(%d) REG05=%02X(%d)\n",
               stage, reg0b, ok0b, reg01, ok01, reg02, ok02, reg04, ok04, reg05, ok05);
    log_printf("[SGM41562][%s] REG06=%02X(%d,FET_DIS=%d) REG07=%02X(%d) REG08=%02X(%d,PG_STAT=%d) REG09=%02X(%d)\n",
               stage,
               reg06, ok06, (reg06 & kSgmShippingEnableMask) != 0,
               reg07, ok07,
               reg08, ok08, (reg08 & kSgmPgStatMask) != 0,
               reg09, ok09);
}

static bool InitSgm41562(const char *stage)
{
    for (int attempt = 1; attempt <= 2; ++attempt)
    {
        EnsureSgm41562I2cBus();
        if (sgm41562->Init())
        {
            log_printf("Sgm41562 init successful [%s, attempt=%d, type=%s]\n",
                       stage,
                       attempt,
                       cpp_bus_driver::Sgm41562xx::ChipTypeToString(sgm41562->GetChipType()));

            if (!sgm41562->SetShippingModeDelay(
                    cpp_bus_driver::Sgm41562xx::ShippingModeDelay::k1Second))
            {
                log_printf("Sgm41562 set shipping mode delay fail [%s]\n", stage);
            }
            return true;
        }

        log_printf("Sgm41562 init fail [%s, attempt=%d]\n", stage, attempt);
        LogSgm41562Diagnostics(stage);
        if (attempt == 1)
        {
            delay(50);
        }
    }
    return false;
}

static bool TryEnterShippingMode(bool &usb_vin_present, bool &i2c_ok)
{
    usb_vin_present = false;
    i2c_ok = false;

    EnsureSgm41562I2cBus();

    if (sgm41562->GetChipType() == cpp_bus_driver::Sgm41562xx::ChipType::kUnknown)
    {
        log_printf("[SGM41562] not initialized before shipping mode, retrying init\n");
        InitSgm41562("power_off_retry");
    }

    if (sgm41562->GetChipType() != cpp_bus_driver::Sgm41562xx::ChipType::kUnknown)
    {
        sgm41562->SetShippingModeDelay(
            cpp_bus_driver::Sgm41562xx::ShippingModeDelay::k1Second);
        if (sgm41562->SetShippingModeEnable(true))
        {
            i2c_ok = true;
            log_printf("[SGM41562] driver SetShippingModeEnable(true) ok\n");
        }
        else
        {
            log_printf("[SGM41562] driver SetShippingModeEnable(true) failed, trying raw fallback\n");
        }
    }

    if (!i2c_ok)
    {
        EnsureSgm41562I2cBus();
        uint8_t tx_status = 0xFF;
        if (!Sgm41562RawProbe(tx_status))
        {
            log_printf("[SGM41562] raw fallback probe failed (tx_err=%u)\n", tx_status);
            ScanI2c1Bus("power_off_fail");
            return false;
        }

        const bool wd_ok = Sgm41562RawUpdateBits(kSgmRegTimerWatchdog, kSgmWatchdogMask, 0x00);
        const bool dgl_ok = Sgm41562RawUpdateBits(kSgmRegFaultShipping, kSgmShippingDelayMask, 0x00);
        const bool fet_ok = Sgm41562RawUpdateBits(kSgmRegMiscControl, kSgmShippingEnableMask, kSgmShippingEnableMask);
        i2c_ok = dgl_ok && fet_ok;
        log_printf("[SGM41562] raw fallback write: wd=%d dgl=%d fet=%d\n",
                   static_cast<int>(wd_ok), static_cast<int>(dgl_ok), static_cast<int>(fet_ok));
    }

    if (i2c_ok)
    {
        uint8_t reg06 = 0, reg08 = 0;
        const bool ok06 = Sgm41562RawReadReg(kSgmRegMiscControl, reg06);
        const bool ok08 = Sgm41562RawReadReg(kSgmRegSystemStatus, reg08);
        if (ok08)
        {
            usb_vin_present = (reg08 & kSgmPgStatMask) != 0;
        }
        log_printf("[SGM41562] post-cmd REG06=%02X(%d,FET_DIS=%d) REG08=%02X(%d,PG_STAT=%d)\n",
                   reg06, ok06, (reg06 & kSgmShippingEnableMask) != 0,
                   reg08, ok08, static_cast<int>(usb_vin_present));
        if (usb_vin_present)
        {
            log_printf("[SGM41562] USB/VIN present (PG_STAT=1): shipping mode disconnects battery only and exits within 64ms while VIN is plugged in\n");
        }
    }

    return i2c_ok;
}

void log_printf(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);

    char buffer[1024];
    vsnprintf(buffer, sizeof(buffer), fmt, args);

    Serial.print(buffer);
    if ((BLE_Uart_Op.initialization_flag == true) && (BLE_Uart_Op.connection.state_flag == BLE_Uart_Op.state::CONNECTED))
    {
        bleuart.print(buffer);
    }

    va_end(args);
}

// 通过 0x9F 命令读取原始 JEDEC ID，并据此识别 Flash 型号。
// 不调用 Adafruit_SPIFlash::begin()，避免其状态寄存器和四线模式配置影响识别结果。
// nrfx 头文件与核心驱动的成功码定义可能不同，导致传输返回值误报失败。
// 保持上游库原样，记录传输返回值，但本测试仅以收到的 ID 字节匹配结果为准。
// 此测试不验证存储区读写，也不代表已经完成 Flash 的完整初始化。
static bool Flash_Identify_By_JEDEC(const char *stage)
{
    uint8_t id[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    flashTransport.begin();
    const bool wake_ok = flashTransport.runCommand(0xAB);
    delay(1);
    const bool read_ok = flashTransport.readCommand(SFLASH_CMD_READ_JEDEC_ID, id, sizeof(id));
    Flash_Direct_JedecID = ((uint32_t)id[0] << 16) | ((uint32_t)id[1] << 8) | id[2];
    const bool supported = id[0] == 0xBA && id[2] == 0x16 &&
                           (id[1] == 0x60 || id[1] == 0x40);
    Flash_Direct_SizeKB = supported ? 4096 : 0;
    flashTransport.runCommand(0xB9); // 识别完成后立即发送深度掉电命令。
    delayMicroseconds(10);           // 等待命令执行后再关闭 QSPI。
    flash.end();                     // 释放 QSPI，避免外设持续运行影响低功耗。

    log_printf("[FLASH] %s JEDEC: wake=%d read=%d raw=%02X %02X %02X %02X id=0x%06lX; QSPI released\n",
               stage, (int)wake_ok, (int)read_ok, id[0], id[1], id[2], id[3],
               (unsigned long)Flash_Direct_JedecID);
    log_printf("[FLASH] %s result: supported=%d (%s)\n", stage,
               (int)supported,
               supported ? (Flash_Direct_JedecID == 0xBA4016 ? "ZD25Q32D" : "ZD25WQ32C") : "unknown");
    if (!read_ok && supported)
        log_printf("[FLASH] %s note: JEDEC bytes match a supported chip although QSPI transport reported failure; chip identification uses the returned ID\n", stage);
    return supported;
}

void Vibration_Motor_Trigger(uint32_t delay_ms)
{
    digitalWrite(VIBRATION_MOTOR_DATA, HIGH);
    delay(delay_ms);
    digitalWrite(VIBRATION_MOTOR_DATA, LOW);
}

bool Key_Scanning(void)
{
    if (Button_Triggered_OP.trigger_start_flag == false)
    {
        if (digitalRead(Button_Triggered_OP.button_number) == Button_Triggered_OP.trigger_level)
        {
            Button_Triggered_OP.trigger_start_flag = true;

            log_printf("press button to trigger start");
            Button_Triggered_OP.high_triggered_count = 0;
            Button_Triggered_OP.low_triggered_count = 0;
            Button_Triggered_OP.paragraph_triggered_count = 0;
            Button_Triggered_OP.paragraph_triggered_level = -1;
            Button_Triggered_OP.trigger_flag = true;
            Button_Triggered_OP.timing_flag = true;
        }
    }
    if (Button_Triggered_OP.timing_flag == true)
    {
        Button_Triggered_OP.cycletime_2 = millis() + 1000; // timing 1000ms off
        Button_Triggered_OP.timing_flag = false;
    }
    if (Button_Triggered_OP.trigger_flag == true)
    {
        if (millis() > Button_Triggered_OP.cycletime_1)
        {
            if (digitalRead(Button_Triggered_OP.button_number) == HIGH)
            {
                Button_Triggered_OP.high_triggered_count++;
                if (Button_Triggered_OP.paragraph_triggered_level != HIGH)
                {
                    Button_Triggered_OP.paragraph_triggered_count++;
                    Button_Triggered_OP.paragraph_triggered_level = HIGH;
                }
            }
            else if (digitalRead(Button_Triggered_OP.button_number) == LOW)
            {
                Button_Triggered_OP.low_triggered_count++;
                if (Button_Triggered_OP.paragraph_triggered_level != LOW)
                {
                    Button_Triggered_OP.paragraph_triggered_count++;
                    Button_Triggered_OP.paragraph_triggered_level = LOW;
                }
            }
            Button_Triggered_OP.cycletime_1 = millis() + 50;
        }

        if (Button_Triggered_OP.timing_flag == false)
        {
            if (millis() > Button_Triggered_OP.cycletime_2)
            {
                log_printf("end\n");
                log_printf("high_triggered_count: %d\n", Button_Triggered_OP.high_triggered_count);
                log_printf("low_triggered_count: %d\n", Button_Triggered_OP.low_triggered_count);
                log_printf("paragraph_triggered_count: %d\n", Button_Triggered_OP.paragraph_triggered_count);

                Button_Triggered_OP.trigger_flag = false;
                Button_Triggered_OP.trigger_start_flag = false;

                if ((Button_Triggered_OP.paragraph_triggered_count == 2)) // single click
                {
                    Button_Triggered_OP.current_state = Button_Triggered_OP.gesture::SINGLE_CLICK;
                    log_printf("key triggered: SINGLE_CLICK\n");
                    Vibration_Motor_Trigger(150);
                    return true;
                }
                else if ((Button_Triggered_OP.paragraph_triggered_count == 4)) // double click
                {
                    Button_Triggered_OP.current_state = Button_Triggered_OP.gesture::DOUBLE_CLICK;
                    log_printf("key triggered: DOUBLE_CLICK\n");
                    Vibration_Motor_Trigger(150);
                    delay(100);
                    Vibration_Motor_Trigger(150);
                    return true;
                }
                else if ((Button_Triggered_OP.paragraph_triggered_count == 1)) // long press
                {
                    Button_Triggered_OP.current_state = Button_Triggered_OP.gesture::LONG_PRESS;
                    log_printf("key triggered: LONG_PRESS\n");
                    Vibration_Motor_Trigger(500);
                    return true;
                }
            }
        }
    }

    return false;
}

// callback invoked when central connects
void connect_callback(uint16_t conn_handle)
{
    // Get the reference to current connection
    BLEConnection *connection = Bluefruit.Connection(conn_handle);

    char central_name[32] = {0};
    connection->getPeerName(central_name, sizeof(central_name));

    Serial.print("Connected to ");
    Serial.println(central_name);

    strcpy(BLE_Uart_Op.connection.device_name, central_name);

    BLE_Uart_Op.connection.state_flag = BLE_Uart_Op.state::CONNECTED;
}

/**
 * Callback invoked when a connection is dropped
 * @param conn_handle connection where this event happens
 * @param reason is a BLE_HCI_STATUS_CODE which can be found in ble_hci.h
 */
void disconnect_callback(uint16_t conn_handle, uint8_t reason)
{
    (void)conn_handle;
    (void)reason;

    Serial.println();
    Serial.print("Disconnected, reason = 0x");
    Serial.println(reason, HEX);
    BLE_Uart_Op.connection.state_flag = BLE_Uart_Op.state::UNCONNECTED;
}

void startAdv(void)
{
    // Advertising packet
    Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
    Bluefruit.Advertising.addTxPower();

    // Include bleuart 128-bit uuid
    Bluefruit.Advertising.addService(bleuart);

    // Secondary Scan Response packet (optional)
    // Since there is no room for 'Name' in Advertising packet
    Bluefruit.ScanResponse.addName();

    /* Start Advertising
     * - Enable auto advertising if disconnected
     * - Interval:  fast mode = 20 ms, slow mode = 152.5 ms
     * - Timeout for fast mode is 30 seconds
     * - Start(timeout) with timeout = 0 will advertise forever (until connected)
     *
     * For recommended advertising interval
     * https://developer.apple.com/library/content/qa/qa1931/_index.html
     */
    Bluefruit.Advertising.restartOnDisconnect(true);
    Bluefruit.Advertising.setInterval(32, 244); // in unit of 0.625 ms
    Bluefruit.Advertising.setFastTimeout(30);   // number of seconds in fast mode
    Bluefruit.Advertising.start(0);             // 0 = Don't stop advertising after n seconds
}

bool BLE_Uart_Initialization(void)
{
    // Setup the BLE LED to be enabled on CONNECT
    // Note: This is actually the default behavior, but provided
    // here in case you want to control this LED manually via PIN 19
    // Bluefruit.autoConnLed(true);

    // Config the peripheral connection with maximum bandwidth
    // more SRAM required by SoftDevice
    // Note: All config***() function must be called before begin()
    Bluefruit.configPrphBandwidth(BANDWIDTH_MAX);

    if (Bluefruit.begin() == false)
    {
        Serial.println("BLE initialization failed");
        return false;
    }
    Serial.println("BLE initialization successful");

    Bluefruit.setTxPower(8); // Check bluefruit.h for supported values
    // Bluefruit.setName(getMcuUniqueID()); // useful testing with multiple central connections
    Bluefruit.Periph.setConnectCallback(connect_callback);
    Bluefruit.Periph.setDisconnectCallback(disconnect_callback);

    // To be consistent OTA DFU should be added first if it exists
    bledfu.begin();

    // Configure and Start Device Information Service
    bledis.setManufacturer("LILYGO Industries");
    bledis.setModel("T-Impulse-Plus");
    bledis.begin();

    // Configure and Start BLE Uart Service
    bleuart.begin();

    // Set up and start advertising
    startAdv();

    Serial.println("Please use the BLE debugging tool to connect to the development board.");
    Serial.println("Once connected, enter character(s) that you wish to send");

    return true;
}

bool SX1262_Set_Default_Parameters(String *assertion)
{
    if (radio.setFrequency(SX1262_OP.frequency.value) == RADIOLIB_ERR_INVALID_FREQUENCY)
    {
        *assertion = "Failed to set frequency value";
        return false;
    }
    if (radio.setBandwidth(SX1262_OP.bandwidth.value) == RADIOLIB_ERR_INVALID_BANDWIDTH)
    {
        *assertion = "Failed to set bandwidth value";
        return false;
    }
    if (radio.setOutputPower(SX1262_OP.output_power.value) == RADIOLIB_ERR_INVALID_OUTPUT_POWER)
    {
        *assertion = "Failed to set output_power value";
        return false;
    }
    if (radio.setCurrentLimit(SX1262_OP.current_limit.value) == RADIOLIB_ERR_INVALID_CURRENT_LIMIT)
    {
        *assertion = "Failed to set current_limit value";
        return false;
    }
    if (radio.setPreambleLength(SX1262_OP.preamble_length.value) == RADIOLIB_ERR_INVALID_PREAMBLE_LENGTH)
    {
        *assertion = "Failed to set preamble_length value";
        return false;
    }
    if (radio.setCRC(SX1262_OP.crc.value) == RADIOLIB_ERR_INVALID_CRC_CONFIGURATION)
    {
        *assertion = "Failed to set crc value";
        return false;
    }
    if (SX1262_OP.current_mode == SX1262_OP.mode::LORA)
    {
        if (radio.setSpreadingFactor(SX1262_OP.spreading_factor.value) == RADIOLIB_ERR_INVALID_SPREADING_FACTOR)
        {
            *assertion = "Failed to set spreading_factor value";
            return false;
        }
        if (radio.setCodingRate(SX1262_OP.coding_rate.value) == RADIOLIB_ERR_INVALID_CODING_RATE)
        {
            *assertion = "Failed to set coding_rate value";
            return false;
        }
        if (radio.setSyncWord(SX1262_OP.sync_word.value) != RADIOLIB_ERR_NONE)
        {
            *assertion = "Failed to set sync_word value";
            return false;
        }
    }
    else
    {
    }
    return true;
}

void Window_Init(System_Window Window)
{
    switch (Window)
    {
    case System_Window::HOME:
        System_Op.sleep_count = 0;
        break;
    case System_Window::FLASH_TEST:
        System_Op.init_flag.flash = Flash_Identify_By_JEDEC("window");

        break;

    case System_Window::BATTERY_TEST:
        InitSgm41562("battery_window");

        // Measure battery
        pinMode(BATTERY_ADC_DATA, INPUT);
        pinMode(BATTERY_MEASUREMENT_CONTROL, OUTPUT);
        digitalWrite(BATTERY_MEASUREMENT_CONTROL, HIGH); // Turn on battery voltage measurement

        Battery_Control_Switch = true;

        // Set the analog reference to 3.0V (default = 3.6V)
        analogReference(AR_INTERNAL_3_0);
        // Set the resolution to 12-bit (0..4095)
        analogReadResolution(12); // Can be 8, 10, 12 or 14

        break;

    case System_Window::IMU_TEST:
        Wire.setPins(ICM20948_SDA, ICM20948_SCL);
        Wire.begin();

        System_Op.init_flag.imu = InitImuByI2cAddress("imu_window");
        if (System_Op.init_flag.imu && Imu_Kind == ImuKind::kIcm20948)
        {
            /*  This is a method to calibrate. You have to determine the minimum and maximum
             *  raw acceleration values of the axes determined in the range +/- 2 g.
             *  You call the function as follows: setAccOffsets(xMin,xMax,yMin,yMax,zMin,zMax);
             *  The parameters are floats.
             *  The calibration changes the slope / ratio of raw acceleration vs g. The zero point
             *  is set as (min + max)/2.
             */
            // myIMU.setAccOffsets(-16330.0, 16450.0, -16600.0, 16180.0, -16520.0, 16690.0);

            /* The starting point, if you position the ICM20948 flat, is not necessarily 0g/0g/1g for x/y/z.
             * The autoOffset function measures offset. It assumes your ICM20948 is positioned flat with its
             * x,y-plane. The more you deviate from this, the less accurate will be your results.
             * It overwrites the zero points of setAccOffsets, but keeps the correction of the slope.
             * The function also measures the offset of the gyroscope data. The gyroscope offset does not
             * depend on the positioning.
             * This function needs to be called after setAccsOffsets but before other settings since it will
             * overwrite settings!
             * You can query the offsets with the functions:
             * xyzFloat getAccOffsets() and xyzFloat getGyrOffsets()
             * You can apply the offsets using:
             * setAccOffsets(xyzFloat yourOffsets) and setGyrOffsets(xyzFloat yourOffsets)
             */
            log_printf("position your icm20948 flat and don't move it - calibrating...\n");
            delay(1000);
            myIMU.autoOffsets();
            log_printf("done!\n");

            /* enables or disables the acceleration sensor, default: enabled */
            // myIMU.enableAcc(true);

            /*  ICM20948_ACC_RANGE_2G      2 g   (default)
             *  ICM20948_ACC_RANGE_4G      4 g
             *  ICM20948_ACC_RANGE_8G      8 g
             *  ICM20948_ACC_RANGE_16G    16 g
             */
            myIMU.setAccRange(ICM20948_ACC_RANGE_2G);

            /*  Choose a level for the Digital Low Pass Filter or switch it off.
             *  ICM20948_DLPF_0, ICM20948_DLPF_2, ...... ICM20948_DLPF_7, ICM20948_DLPF_OFF
             *
             *  IMPORTANT: This needs to be ICM20948_DLPF_7 if DLPF is used in cycle mode!
             *
             *  DLPF       3dB Bandwidth [Hz]      Output Rate [Hz]
             *    0              246.0               1125/(1+ASRD)
             *    1              246.0               1125/(1+ASRD)
             *    2              111.4               1125/(1+ASRD)
             *    3               50.4               1125/(1+ASRD)
             *    4               23.9               1125/(1+ASRD)
             *    5               11.5               1125/(1+ASRD)
             *    6                5.7               1125/(1+ASRD)
             *    7              473.0               1125/(1+ASRD)
             *    OFF           1209.0               4500
             *
             *    ASRD = Accelerometer Sample Rate Divider (0...4095)
             *    You achieve lowest noise using level 6
             */
            myIMU.setAccDLPF(ICM20948_DLPF_6);

            /*  Acceleration sample rate divider divides the output rate of the accelerometer.
             *  Sample rate = Basic sample rate / (1 + divider)
             *  It can only be applied if the corresponding DLPF is not off!
             *  Divider is a number 0...4095 (different range compared to gyroscope)
             *  If sample rates are set for the accelerometer and the gyroscope, the gyroscope
             *  sample rate has priority.
             */
            // myIMU.setAccSampleRateDivider(10);

            /* You can set the following modes for the magnetometer:
             * AK09916_PWR_DOWN          Power down to save energy
             * AK09916_TRIGGER_MODE      Measurements on request, a measurement is triggered by
             *                           calling setMagOpMode(AK09916_TRIGGER_MODE)
             * AK09916_CONT_MODE_10HZ    Continuous measurements, 10 Hz rate
             * AK09916_CONT_MODE_20HZ    Continuous measurements, 20 Hz rate
             * AK09916_CONT_MODE_50HZ    Continuous measurements, 50 Hz rate
             * AK09916_CONT_MODE_100HZ   Continuous measurements, 100 Hz rate (default)
             */
            myIMU.setMagOpMode(AK09916_CONT_MODE_20HZ);
        }

        break;

    case System_Window::GPS_TEST:
        Serial2.setPins(GPS_UART_TX, GPS_UART_RX);
        Serial2.begin(38400);

        digitalWrite(GPS_EN, LOW); // gps打开

        Gps_Positioning_Flag = false;
        Gps_Positioning_Time = -5;

        break;
    case System_Window::LORA_TEST:
    {
        Custom_SPI_3.begin();
        Custom_SPI_3.setClockDivider(SPI_CLOCK_DIV2);

        int16_t state = radio.begin(
            434.0, 125.0, 9, 7, RADIOLIB_SX126X_SYNC_WORD_PRIVATE, 10, 8,
            SX1262_TCXO_VOLTAGE, SX1262_USE_REGULATOR_LDO);
        if (state != RADIOLIB_ERR_NONE)
        {
            log_printf("sx1262 init fail\n");
            log_printf("error code: %d\n", state);

            System_Op.init_flag.lora = false;
        }
        else
        {
            log_printf("sx1262 init successful\n");

            radio.setRfSwitchPins(SX1262_RF_VC2, SX1262_RF_VC1);

            radio.setDio1Action([]()
                                { SX1262_OP.operation_flag = true; });

            String buffer_str;
            if (SX1262_Set_Default_Parameters(&buffer_str) == false)
            {
                log_printf("sx1262 failed to set default parameters\n");
                log_printf("sx1262 assertion: %s\n", buffer_str.c_str());
                System_Op.init_flag.lora = false;
            }

            if (radio.startReceive() != RADIOLIB_ERR_NONE)
            {
                log_printf("sx1262 failed to start receive\n");
            }

            display.clearDisplay();
            display.setCursor(0, 0);
            display.printf("Lora Y UNC");
            display.display();

            System_Op.init_flag.lora = true;
        }

        break;
    }

    default:
        break;
    }
}

void Window_End(System_Window Window)
{
    switch (Window)
    {
    case System_Window::HOME:
        CycleTime = 0;
        break;
    case System_Window::FLASH_TEST:
        // 识别函数已完成深度掉电并释放 QSPI，此处只恢复引脚。
        pinMode(ZD25WQ32C_SCLK, INPUT);
        pinMode(ZD25WQ32C_CS, INPUT);
        pinMode(ZD25WQ32C_IO0, INPUT);
        pinMode(ZD25WQ32C_IO1, INPUT);
        pinMode(ZD25WQ32C_IO2, INPUT);
        pinMode(ZD25WQ32C_IO3, INPUT);
        CycleTime = 0;
        break;
    case System_Window::BATTERY_TEST:
        digitalWrite(BATTERY_MEASUREMENT_CONTROL, LOW); // Turn off battery voltage measurement
        CycleTime = 0;
        break;
    case System_Window::IMU_TEST:
        if (Imu_Kind == ImuKind::kIcm20948)
        {
            myIMU.sleep(true);
        }
        else if (Imu_Kind == ImuKind::kQmi8658Qmc6309)
        {
            SleepQmi8658Qmc6309();
        }
        Wire.end();
        pinMode(ICM20948_SDA, INPUT);
        pinMode(ICM20948_SCL, INPUT);
        CycleTime = 0;
        break;
    case System_Window::GPS_TEST:
        Serial2.end();
        digitalWrite(GPS_EN, HIGH); // gps关闭
        CycleTime = 0;
        break;
    case System_Window::LORA_TEST:
        radio.sleep();
        Custom_SPI_3.end();
        pinMode(SX1262_MISO, INPUT);
        pinMode(SX1262_MOSI, INPUT);
        pinMode(SX1262_SCLK, INPUT);
        pinMode(SX1262_CS, INPUT);
        pinMode(SX1262_DIO1, INPUT);
        pinMode(SX1262_RST, INPUT);
        pinMode(SX1262_BUSY, INPUT);
        pinMode(SX1262_RF_VC1, INPUT);
        pinMode(SX1262_RF_VC2, INPUT);
        CycleTime = 0;
        break;

    default:
        break;
    }
}

void System_Sleep(bool mode)
{
    if (mode == true)
    {
        Serial.end();

        pinMode(SCREEN_SDA, INPUT);
        pinMode(SCREEN_SCL, INPUT);
        Wire1.end();

        pinMode(VIBRATION_MOTOR_DATA, INPUT);

        pinMode(GPS_EN, INPUT);

        sgm41562->Deinit();
        pinMode(SGM41562_SDA, INPUT);
        pinMode(SGM41562_SCL, INPUT);

        digitalWrite(RT9080_EN, LOW);
        pinMode(RT9080_EN, INPUT_PULLDOWN);

        // 停止广播
        Bluefruit.Advertising.stop();
    }
    else
    {
        // 3.3V Power ON
        pinMode(RT9080_EN, OUTPUT);
        digitalWrite(RT9080_EN, HIGH);
        delay(100);

        Serial.begin(115200);

        InitSgm41562("wake");

        Bluefruit.Advertising.start(0); // 0 = Don't stop advertising after n seconds

        pinMode(VIBRATION_MOTOR_DATA, OUTPUT);
        digitalWrite(VIBRATION_MOTOR_DATA, LOW);

        pinMode(GPS_EN, OUTPUT);
        digitalWrite(GPS_EN, HIGH); // gps关闭

        Wire1.setPins(SCREEN_SDA, SCREEN_SCL);
        Wire1.begin();
        if (display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS) == false)
        {
            log_printf("ssd1306 init fail\n");
            System_Op.init_flag.screen = false;
        }
        else
        {
            log_printf("ssd1306 init successful\n");
            System_Op.init_flag.screen = true;
        }
    }
}

void setup()
{
    Serial.begin(115200);

    // 3.3V Power ON
    pinMode(RT9080_EN, OUTPUT);
    digitalWrite(RT9080_EN, HIGH);
    delay(100);

    Wire1.setPins(SCREEN_SDA, SCREEN_SCL);
    Wire1.begin();
    // SSD1306_SWITCHCAPVCC = generate display voltage from 3.3V internally
    if (display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS) == false)
    {
        log_printf("ssd1306 init fail\n");
        System_Op.init_flag.screen = false;
    }
    else
    {
        log_printf("ssd1306 init successful\n");
        System_Op.init_flag.screen = true;
    }

    display.setOffsetCursor(32, 32);
    display.clearDisplay();
    display.fillScreen(WHITE);
    display.setTextColor(BLACK);
    display.setCursor(15, 10);
    display.printf("LILYGO");
    display.display();

    display.setTextColor(WHITE);

    delay(1000);

    uint8_t serial_init_count = 0;
    while (!Serial)
    {
        delay(100); // wait for native usb
        serial_init_count++;
        if (serial_init_count > 30)
        {
            break;
        }
    }

    log_printf("[T-Impulse_Plus_%s][%s]_firmware_%s\n", BOARD_VERSION, SOFTWARE_NAME, SOFTWARE_LASTEDITTIME);

    pinMode(TTP223_KEY, INPUT);

    pinMode(GPS_EN, OUTPUT);
    digitalWrite(GPS_EN, HIGH); // gps关闭

    pinMode(VIBRATION_MOTOR_DATA, OUTPUT);
    digitalWrite(VIBRATION_MOTOR_DATA, LOW);

    if (BLE_Uart_Initialization() == true)
    {
        BLE_Uart_Op.initialization_flag = true;
        log_printf("BLE_Uart_Initialization successful\n");
    }
    else
    {
        BLE_Uart_Op.initialization_flag = false;
        log_printf("BLE_Uart_Initialization fail\n");
    }

    InitSgm41562("setup");
    LogSgm41562Diagnostics("setup_after_init");
    ScanI2c1Bus("setup");

    System_Op.init_flag.flash = Flash_Identify_By_JEDEC("setup");
    pinMode(ZD25WQ32C_SCLK, INPUT);
    pinMode(ZD25WQ32C_CS, INPUT);
    pinMode(ZD25WQ32C_IO0, INPUT);
    pinMode(ZD25WQ32C_IO1, INPUT);
    pinMode(ZD25WQ32C_IO2, INPUT);
    pinMode(ZD25WQ32C_IO3, INPUT);

    Wire.setPins(ICM20948_SDA, ICM20948_SCL);
    Wire.begin();

    System_Op.init_flag.imu = InitImuByI2cAddress("setup");
    if (System_Op.init_flag.imu && Imu_Kind == ImuKind::kIcm20948)
    {
        /*  This is a method to calibrate. You have to determine the minimum and maximum
         *  raw acceleration values of the axes determined in the range +/- 2 g.
         *  You call the function as follows: setAccOffsets(xMin,xMax,yMin,yMax,zMin,zMax);
         *  The parameters are floats.
         *  The calibration changes the slope / ratio of raw acceleration vs g. The zero point
         *  is set as (min + max)/2.
         */
        // myIMU.setAccOffsets(-16330.0, 16450.0, -16600.0, 16180.0, -16520.0, 16690.0);

        /* The starting point, if you position the ICM20948 flat, is not necessarily 0g/0g/1g for x/y/z.
         * The autoOffset function measures offset. It assumes your ICM20948 is positioned flat with its
         * x,y-plane. The more you deviate from this, the less accurate will be your results.
         * It overwrites the zero points of setAccOffsets, but keeps the correction of the slope.
         * The function also measures the offset of the gyroscope data. The gyroscope offset does not
         * depend on the positioning.
         * This function needs to be called after setAccsOffsets but before other settings since it will
         * overwrite settings!
         * You can query the offsets with the functions:
         * xyzFloat getAccOffsets() and xyzFloat getGyrOffsets()
         * You can apply the offsets using:
         * setAccOffsets(xyzFloat yourOffsets) and setGyrOffsets(xyzFloat yourOffsets)
         */
        log_printf("position your icm20948 flat and don't move it - calibrating...\n");
        delay(1000);
        myIMU.autoOffsets();
        log_printf("done!\n");

        /* enables or disables the acceleration sensor, default: enabled */
        // myIMU.enableAcc(true);

        /*  ICM20948_ACC_RANGE_2G      2 g   (default)
         *  ICM20948_ACC_RANGE_4G      4 g
         *  ICM20948_ACC_RANGE_8G      8 g
         *  ICM20948_ACC_RANGE_16G    16 g
         */
        myIMU.setAccRange(ICM20948_ACC_RANGE_2G);

        /*  Choose a level for the Digital Low Pass Filter or switch it off.
         *  ICM20948_DLPF_0, ICM20948_DLPF_2, ...... ICM20948_DLPF_7, ICM20948_DLPF_OFF
         *
         *  IMPORTANT: This needs to be ICM20948_DLPF_7 if DLPF is used in cycle mode!
         *
         *  DLPF       3dB Bandwidth [Hz]      Output Rate [Hz]
         *    0              246.0               1125/(1+ASRD)
         *    1              246.0               1125/(1+ASRD)
         *    2              111.4               1125/(1+ASRD)
         *    3               50.4               1125/(1+ASRD)
         *    4               23.9               1125/(1+ASRD)
         *    5               11.5               1125/(1+ASRD)
         *    6                5.7               1125/(1+ASRD)
         *    7              473.0               1125/(1+ASRD)
         *    OFF           1209.0               4500
         *
         *    ASRD = Accelerometer Sample Rate Divider (0...4095)
         *    You achieve lowest noise using level 6
         */
        myIMU.setAccDLPF(ICM20948_DLPF_6);

        /*  Acceleration sample rate divider divides the output rate of the accelerometer.
         *  Sample rate = Basic sample rate / (1 + divider)
         *  It can only be applied if the corresponding DLPF is not off!
         *  Divider is a number 0...4095 (different range compared to gyroscope)
         *  If sample rates are set for the accelerometer and the gyroscope, the gyroscope
         *  sample rate has priority.
         */
        // myIMU.setAccSampleRateDivider(10);

        /* You can set the following modes for the magnetometer:
         * AK09916_PWR_DOWN          Power down to save energy
         * AK09916_TRIGGER_MODE      Measurements on request, a measurement is triggered by
         *                           calling setMagOpMode(AK09916_TRIGGER_MODE)
         * AK09916_CONT_MODE_10HZ    Continuous measurements, 10 Hz rate
         * AK09916_CONT_MODE_20HZ    Continuous measurements, 20 Hz rate
         * AK09916_CONT_MODE_50HZ    Continuous measurements, 50 Hz rate
         * AK09916_CONT_MODE_100HZ   Continuous measurements, 100 Hz rate (default)
         */
        myIMU.setMagOpMode(AK09916_CONT_MODE_20HZ);
    }

    if (Imu_Kind == ImuKind::kIcm20948)
    {
        myIMU.sleep(true);
    }
    else if (Imu_Kind == ImuKind::kQmi8658Qmc6309)
    {
        SleepQmi8658Qmc6309();
    }
    Wire.end();
    pinMode(ICM20948_SDA, INPUT);
    pinMode(ICM20948_SCL, INPUT);

    Custom_SPI_3.begin();
    Custom_SPI_3.setClockDivider(SPI_CLOCK_DIV2);
    int16_t state = radio.begin(
        434.0, 125.0, 9, 7, RADIOLIB_SX126X_SYNC_WORD_PRIVATE, 10, 8,
        SX1262_TCXO_VOLTAGE, SX1262_USE_REGULATOR_LDO);
    if (state != RADIOLIB_ERR_NONE)
    {
        log_printf("sx1262 init fail\n");
        log_printf("error code: %d\n", state);

        System_Op.init_flag.lora = false;
    }
    else
    {
        log_printf("sx1262 init successful\n");

        radio.setRfSwitchPins(SX1262_RF_VC2, SX1262_RF_VC1);

        radio.setDio1Action([]()
                            { SX1262_OP.operation_flag = true; });

        String buffer_str;
        if (SX1262_Set_Default_Parameters(&buffer_str) == false)
        {
            log_printf("sx1262 failed to set default parameters\n");
            log_printf("sx1262 assertion: %s\n", buffer_str.c_str());
            System_Op.init_flag.lora = false;
        }

        if (radio.startReceive() != RADIOLIB_ERR_NONE)
        {
            log_printf("sx1262 failed to start receive\n");
        }
    }

    radio.sleep();
    Custom_SPI_3.end();
    pinMode(SX1262_MISO, INPUT);
    pinMode(SX1262_MOSI, INPUT);
    pinMode(SX1262_SCLK, INPUT);
    pinMode(SX1262_CS, INPUT);
    pinMode(SX1262_DIO1, INPUT);
    pinMode(SX1262_RST, INPUT);
    pinMode(SX1262_BUSY, INPUT);
    pinMode(SX1262_RF_VC1, INPUT);
    pinMode(SX1262_RF_VC2, INPUT);

    Window_Init(Current_Window);

    Vibration_Motor_Trigger(150);
}

void loop()
{
    if (Key_Scanning() == true)
    {
        switch (Button_Triggered_OP.current_state)
        {
        case Button_Triggered_OP.gesture::SINGLE_CLICK:

            switch (Current_Window)
            {
            case System_Window::HOME:
                System_Op.sleep_count = 0;
                break;
            case System_Window::BATTERY_TEST:
                delay(300);

                Battery_Control_Switch = !Battery_Control_Switch;
                if (Battery_Control_Switch == true)
                {
                    digitalWrite(BATTERY_MEASUREMENT_CONTROL, HIGH); // Enable battery voltage measurement
                    log_printf("turn on battery voltage measurement\n");
                }
                else
                {
                    digitalWrite(BATTERY_MEASUREMENT_CONTROL, LOW); // Turn off battery voltage measurement
                    log_printf("turn off battery voltage measurement\n");
                }
                break;
            case System_Window::LORA_TEST:
                if (System_Op.init_flag.lora == true)
                {
                    delay(300);

                    SX1262_OP.device_1.send_flag = true;
                    SX1262_OP.device_1.connection_flag = SX1262_OP.state::CONNECTING;
                    // clear error count watchdog
                    SX1262_OP.device_1.error_count = 0;
                    SX1262_OP.device_1.send_data = 0;

                    CycleTime = 0;
                }
                break;

            default:
                break;
            }

            break;
        case Button_Triggered_OP.gesture::DOUBLE_CLICK:
            if (Current_Window == System_Window::HOME)
            {
                display.clearDisplay();
                display.setCursor(0, 0);
                display.printf("power off");
                display.display();

                log_printf("power off\n");
                LogSgm41562Diagnostics("before_power_off");

                delay(1000);

                bool usb_vin_present = false;
                bool i2c_ok = false;
                TryEnterShippingMode(usb_vin_present, i2c_ok);

                while (1)
                {
                    display.clearDisplay();
                    display.setCursor(0, 0);
                    display.printf("power off");
                    if (!i2c_ok)
                    {
                        display.setCursor(0, 10);
                        display.printf("pmu i2c N");
                        display.setCursor(0, 20);
                        display.printf("i2c:%s", Last_I2c1_Scan_Summary);
                    }
                    else if (usb_vin_present)
                    {
                        display.setCursor(0, 15);
                        display.printf("unplug usb");
                    }
                    display.display();

                    log_printf("power off (i2c_ok=%d usb_vin=%d)\n",
                               static_cast<int>(i2c_ok),
                               static_cast<int>(usb_vin_present));
                    delay(2000);
                    TryEnterShippingMode(usb_vin_present, i2c_ok);
                }

                // System_Sleep(true);

                // systemOff(TTP223_KEY, LOW);
            }
            break;
        case Button_Triggered_OP.gesture::LONG_PRESS:
            Window_End(Current_Window);

            Current_Window_Count++;
            if (Current_Window_Count >= (uint8_t)System_Window::END)
            {
                Current_Window_Count = 0;
            }

            Current_Window = (System_Window)Current_Window_Count;

            Window_Init(Current_Window);
            break;

        default:
            break;
        }
    }

    switch (Current_Window)
    {
    case System_Window::HOME:
    {
        if (millis() > CycleTime)
        {
            System_Op.time = millis();

            display.clearDisplay();
            display.setCursor(17, 0);
            display.printf("T-I-P");
            log_printf("T-Impulse-Plus\n");

            display.setCursor(8, 15);
            uint32_t total_seconds = System_Op.time / 1000;
            uint8_t hours = total_seconds / 3600;
            uint8_t minutes = (total_seconds % 3600) / 60;
            uint8_t seconds = total_seconds % 60;
            display.printf("%02d:%02d:%02d", hours, minutes, seconds);
            log_printf("system time: %02d:%02d:%02d\n", hours, minutes, seconds);

            log_printf(("[T-Impulse_Plus_" + (String)BOARD_VERSION "][" + (String)SOFTWARE_NAME +
                        "]_firmware_" + (String)SOFTWARE_LASTEDITTIME + "\n")
                           .c_str());

            display.display();

            System_Op.sleep_count++;
            if (System_Op.sleep_count > 10)
            {
                display.clearDisplay();
                display.setCursor(0, 10);
                display.printf("light sleep");
                display.display();

                log_printf("light sleep\n");

                delay(1000);

                System_Sleep(true);

                while (1) // 开始睡眠
                {
                    waitForEvent();
                    // systemOff(TTP223_KEY, LOW);
                    delay(1000);

                    if (digitalRead(TTP223_KEY) == LOW)
                    {
                        System_Sleep(false);

                        display.clearDisplay();
                        display.setCursor(10, 10);
                        display.printf("wake up");
                        display.display();

                        log_printf("wake up\n");

                        Window_Init(Current_Window);

                        Vibration_Motor_Trigger(150);

                        delay(1000);
                        break;
                    }
                }
            }

            waitForEvent();

            CycleTime = millis() + 1000;
        }
        break;
    }
    case System_Window::FLASH_TEST:
        if (millis() > CycleTime)
        {
            display.clearDisplay();
            display.setCursor(0, 0);

            if (System_Op.init_flag.flash == true)
            {
                display.printf("Flash Y");
                display.setCursor(0, 10);
                display.printf("%#X", Flash_Direct_JedecID);
                display.setCursor(0, 20);
                display.printf("%dkbytes", Flash_Direct_SizeKB);

                log_printf("flash identification successful\n");
                log_printf("id: %#X\n", Flash_Direct_JedecID);
                log_printf("size: %d kbytes\n", Flash_Direct_SizeKB);
            }
            else
            {
                display.printf("Flash N");

                log_printf("flash identification failed\n");
            }

            display.display();

            CycleTime = millis() + 1000;
        }
        break;

    case System_Window::BATTERY_TEST:

        if (millis() > CycleTime)
        {
            float battery_voltage = (((float)analogRead(BATTERY_ADC_DATA) * ((3000.0 / 4096.0))) / 1000.0) * 2.0;

            log_printf("---battery---\n");

            display.clearDisplay();
            display.setCursor(0, 0);
            display.printf("Battery");
            display.setCursor(0, 10);
            if (Battery_Control_Switch == true)
            {
                display.printf("Switch:ON");
                log_printf("battery switch: on\n");
            }
            else
            {
                display.printf("Switch:OFF");
                log_printf("battery switch: off\n");
            }
            display.setCursor(0, 20);
            display.printf("%.03fv", battery_voltage);

            display.display();

            log_printf("battery voltage: %.03f v\n", battery_voltage);

            log_printf("---sgm41562---\n");

            cpp_bus_driver::Sgm41562xx::IrqStatus irq_status;
            if (sgm41562->GetIrqStatus(irq_status))
            {
                log_printf("irq status:\n");
                log_printf(
                    "  input power fault: %d\n", irq_status.input_power_fault);
                log_printf("  battery over voltage fault: %d\n",
                    irq_status.battery_overvoltage_fault);
            }
            else
            {
                log_printf("failed to read irq status\n");
            }

            cpp_bus_driver::Sgm41562xx::ChipStatus chip_status;
            if (sgm41562->GetChipStatus(chip_status))
            {
                log_printf("chip status:\n");
                log_printf("  charge status: ");
                switch (chip_status.charge_status)
                {
                case cpp_bus_driver::Sgm41562xx::ChargeStatus::kNotCharging:
                    log_printf("not_charging\n");
                    break;
                case cpp_bus_driver::Sgm41562xx::ChargeStatus::kPrecharge:
                    log_printf("precharge\n");
                    break;
                case cpp_bus_driver::Sgm41562xx::ChargeStatus::kCharging:
                    log_printf("charge\n");
                    break;
                case cpp_bus_driver::Sgm41562xx::ChargeStatus::kChargeComplete:
                    log_printf("charge_done\n");
                    break;
                default:
                    log_printf("unknown\n");
                    break;
                }
                log_printf("  input power status: %d\n",
                    chip_status.input_power_good);
            }
            else
            {
                log_printf("failed to read chip status\n");
            }
            log_printf("\n");

            CycleTime = millis() + 1000;
        }

        break;
    case System_Window::IMU_TEST:
        if (millis() > CycleTime)
        {
            if (System_Op.init_flag.imu == true)
            {
                float pitch;
                float roll;
                float yaw;
                if (Imu_Kind == ImuKind::kIcm20948)
                {
                    myIMU.readSensor();
                    pitch = myIMU.getPitch();
                    roll = myIMU.getRoll();
                    const xyzFloat magnetic = myIMU.getMagValues();
                    yaw = atan2f(magnetic.y, magnetic.x) * (180.0f / PI);
                }
                else
                {
                    if (!ReadQmi8658Qmc6309(pitch, roll, yaw))
                    {
                        CycleTime = millis() + 100;
                        break;
                    }
                }

                display.clearDisplay();
                display.setCursor(0, 0);
                display.printf("P:%.1f deg", pitch);
                display.setCursor(0, 10);
                display.printf("R:%.1f deg", roll);
                display.setCursor(0, 20);
                if (isnan(yaw))
                {
                    display.printf("Y:--");
                }
                else
                {
                    display.printf("Y:%.1f deg", yaw);
                }

                display.display();

                log_printf("imu init successful\n");
                log_printf("pitch = %.6f  |  roll = %.6f  |  yaw = %.6f\n", pitch, roll, yaw);

                CycleTime = millis() + 500;
            }
            else
            {
                display.clearDisplay();
                display.setCursor(0, 0);
                display.printf("Imu N");

                display.display();

                log_printf("imu init fail\n");

                CycleTime = millis() + 1000;
            }
        }
        break;

    case System_Window::GPS_TEST:
        while (Serial2.available() && Uart_Rx_Count < MAX_UART_RX_BUFFER_SIZE)
        {
            Uart_Rx_Buffer[Uart_Rx_Count] = Serial2.read();
            Uart_Rx_Count++;
        }

        if (millis() > CycleTime)
        {
            if (Gps_Positioning_Flag == false)
            {
                Gps_Positioning_Time += 5;
            }

            // 检查Serial2是否有可用数据
            if (Uart_Rx_Count >= MAX_UART_RX_BUFFER_SIZE)
            {
                Uart_Rx_Buffer[MAX_UART_RX_BUFFER_SIZE - 1] = '\0';

                // 打印RMC的相关信息
                log_printf("---begin---\n%s \n---end---\n", Uart_Rx_Buffer.get());

                log_printf("---RMC---\n");

                // 创建Rmc对象用于存储解析结果
                cpp_bus_driver::GnssParser::Rmc rmc;

                display.clearDisplay();
                display.setCursor(0, 0);

                if (Gps_Positioning_Flag == false)
                {
                    display.printf("Gps N:%ds", Gps_Positioning_Time);
                    log_printf("Gps N:%ds\n", Gps_Positioning_Time);
                }
                else
                {
                    display.printf("Gps Y:%d s", Gps_Positioning_Time);
                    log_printf("Gps Y:%d s\n", Gps_Positioning_Time);
                }

                // 调用 ParseRmcInfo 进行解码
                if (nrf52840_gnss->ParseRmcInfo(
                        Uart_Rx_Buffer.get(), Uart_Rx_Count, rmc) == true)
                {
                    log_printf("location status: %s\n", (rmc.location_status).c_str());

                    if (rmc.data.update_flag == true)
                    {
                        log_printf("utc data: %d/%d/%d\n", rmc.data.year + 2000, rmc.data.month, rmc.data.day);
                        rmc.data.update_flag = false;
                    }
                    if (rmc.utc.update_flag == true)
                    {
                        log_printf("utc time: %d:%d:%.03f\n", rmc.utc.hour, rmc.utc.minute, rmc.utc.second);
                        log_printf("china time: %d:%d:%.03f\n", (rmc.utc.hour + 8 + 24) % 24, rmc.utc.minute, rmc.utc.second);
                        rmc.utc.update_flag = false;
                    }

                    if ((rmc.location.lat.update_flag == true) && (rmc.location.lat.direction_update_flag == true))
                    {
                        log_printf("location lat degrees: %d \nlocation lat minutes: %.10lf \nlocation lat degrees_minutes: %.10lf \nlocation lat direction: %s\n",
                                   rmc.location.lat.degrees, rmc.location.lat.minutes, rmc.location.lat.degrees_minutes, (rmc.location.lat.direction).c_str());
                        rmc.location.lat.update_flag = false;
                        rmc.location.lat.direction_update_flag = false;

                        display.setCursor(0, 10);
                        display.printf("%.6f", rmc.location.lat.degrees_minutes);

                        Gps_Positioning_Flag = true;
                    }
                    if ((rmc.location.lon.update_flag == true) && (rmc.location.lon.direction_update_flag == true))
                    {
                        log_printf("location lon degrees: %d \nlocation lon minutes: %.10lf \nlocation lon degrees_minutes: %.10lf \nlocation lon direction: %s\n",
                                   rmc.location.lon.degrees, rmc.location.lon.minutes, rmc.location.lon.degrees_minutes, (rmc.location.lon.direction).c_str());
                        rmc.location.lon.update_flag = false;
                        rmc.location.lon.direction_update_flag = false;

                        display.setCursor(0, 20);
                        display.printf("%.6f", rmc.location.lon.degrees_minutes);

                        Gps_Positioning_Flag = true;
                    }

                    display.display();
                }
                else
                {
                    display.printf("invalid");
                    display.setCursor(0, 20);
                    display.printf("invalid");
                    display.display();

                    log_printf("gps data: read fail\n");
                }

                Uart_Rx_Count = 0;
            }
            else
            {
                display.clearDisplay();
                display.setCursor(0, 0);
                display.printf("Gps E:%ds", Gps_Positioning_Time);
                display.display();

                log_printf("Gps E:%ds\n", Gps_Positioning_Time);
            }

            CycleTime = millis() + 5000;
        }

        break;

    case System_Window::LORA_TEST:
        if (System_Op.init_flag.lora == true)
        {
            if (SX1262_OP.device_1.send_flag == true)
            {
                if (millis() > CycleTime)
                {
                    SX1262_OP.send_package[12] = (uint8_t)(SX1262_OP.device_1.send_data >> 24);
                    SX1262_OP.send_package[13] = (uint8_t)(SX1262_OP.device_1.send_data >> 16);
                    SX1262_OP.send_package[14] = (uint8_t)(SX1262_OP.device_1.send_data >> 8);
                    SX1262_OP.send_package[15] = (uint8_t)SX1262_OP.device_1.send_data;

                    display.clearDisplay();
                    display.setCursor(0, 0);
                    display.printf("Lora Y TX");
                    display.setCursor(0, 15);
                    display.printf("tx:%u", SX1262_OP.device_1.send_data);
                    display.display();

                    // send another one
                    log_printf("[SX1262] send packet\n");
                    log_printf("[SX1262] frequency: %.03f mhz\n", SX1262_OP.frequency.value);
                    log_printf("[SX1262] bandwidth: %.03f khz\n", SX1262_OP.bandwidth.value);
                    log_printf("[SX1262] send: %u\n", SX1262_OP.device_1.send_data);
                    log_printf("local_mac[0]: %#010X, local_mac[1]: %#010X\n", Local_MAC[0], Local_MAC[1]);

                    radio.transmit(SX1262_OP.send_package, 16);

                    radio.startReceive();

                    SX1262_OP.operation_flag = false;
                    SX1262_OP.device_1.send_flag = false;
                }
            }

            if (SX1262_OP.operation_flag == true)
            {
                uint8_t receive_package[16] = {'\0'};
                if (radio.readData(receive_package, 16) == RADIOLIB_ERR_NONE)
                {
                    if ((receive_package[0] == 'M') &&
                        (receive_package[1] == 'A') &&
                        (receive_package[2] == 'C') &&
                        (receive_package[3] == ':'))
                    {
                        uint32_t temp_mac[2];
                        temp_mac[0] =
                            ((uint32_t)receive_package[8] << 24) |
                            ((uint32_t)receive_package[9] << 16) |
                            ((uint32_t)receive_package[10] << 8) |
                            (uint32_t)receive_package[11];
                        temp_mac[1] =
                            ((uint32_t)receive_package[4] << 24) |
                            ((uint32_t)receive_package[5] << 16) |
                            ((uint32_t)receive_package[6] << 8) |
                            (uint32_t)receive_package[7];

                        if ((temp_mac[0] != Local_MAC[0]) && (temp_mac[1] != Local_MAC[1]))
                        {
                            SX1262_OP.device_1.mac[0] = temp_mac[0];
                            SX1262_OP.device_1.mac[1] = temp_mac[1];
                            SX1262_OP.device_1.receive_data =
                                ((uint32_t)receive_package[12] << 24) |
                                ((uint32_t)receive_package[13] << 16) |
                                ((uint32_t)receive_package[14] << 8) |
                                (uint32_t)receive_package[15];

                            // packet was successfully received
                            log_printf("[SX1262] received packet\n");

                            // print data of the packet
                            // for (int i = 0; i < 16; i++)
                            // {
                            //    log_printf("[SX1262] Data[%d]: %#X\n", i, receive_package[i]);
                            // }
                            log_printf("[SX1262] receive_mac[0]: %#010X, receive_mac[1]: %#010X\n", temp_mac[0], temp_mac[1]);
                            log_printf("[SX1262] receive_data: %u\n", SX1262_OP.device_1.receive_data);

                            // print RSSI (Received Signal Strength Indicator)
                            SX1262_OP.receive_rssi = radio.getRSSI();
                            log_printf("[SX1262] rssi: %.1f dbm\n", SX1262_OP.receive_rssi);

                            // print SNR (Signal-to-Noise Ratio)
                            SX1262_OP.receive_snr = radio.getSNR();
                            log_printf("[SX1262] snr: %.1f db\n", SX1262_OP.receive_snr);

                            display.clearDisplay();
                            display.setCursor(0, 0);
                            display.printf("Lora Y RX");
                            display.setCursor(0, 10);
                            display.printf("rx:%d", SX1262_OP.device_1.receive_data);
                            display.setCursor(0, 20);
                            display.printf("rssi:%.1fdbm", SX1262_OP.receive_rssi);
                            display.display();

                            SX1262_OP.device_1.send_data = SX1262_OP.device_1.receive_data + 1;

                            SX1262_OP.device_1.send_flag = true;
                            SX1262_OP.device_1.connection_flag = SX1262_OP.state::CONNECTED;

                            // clear error count watchdog
                            SX1262_OP.device_1.error_count = 0;
                            CycleTime = millis() + 3000;
                        }
                    }
                }

                SX1262_OP.operation_flag = false;
            }

            if (millis() > CycleTime_2)
            {
                SX1262_OP.device_1.error_count++;
                if (SX1262_OP.device_1.error_count > 10)
                {
                    SX1262_OP.device_1.error_count = 11;
                    SX1262_OP.device_1.send_data = 0;
                    SX1262_OP.device_1.connection_flag = SX1262_OP.state::UNCONNECTED;

                    display.clearDisplay();
                    display.setCursor(0, 0);
                    display.printf("Lora Y UNC");
                    display.display();
                }
                CycleTime_2 = millis() + 2000;
            }
        }
        else
        {
            if (millis() > CycleTime)
            {
                display.clearDisplay();
                display.setCursor(0, 0);
                display.printf("Lora N");
                display.display();

                log_printf("Lora init fail\n");
                CycleTime = millis() + 1000;
            }
        }

        break;

    default:
        break;
    }

    delay(10);
}
