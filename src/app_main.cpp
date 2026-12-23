#include "console.h"
#include "device.h"

#include <driver/gpio.h>
#include <driver/ledc.h>
#include <esp_check.h>
#include <esp_chip_info.h>
#include <esp_efuse.h>
#include <esp_flash.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "strip_wire.h"
#include <driver/spi_master.h>
#include <esp_attr.h>
#include <fcntl.h>
#include <unistd.h>

#if !CONFIG_IDF_TARGET_ESP32
#error "PandaLED V1.5 requires the original ESP32"
#endif

namespace {
using namespace panda;
constexpr char tag[] = "PandaLED";
constexpr gpio_num_t buttonPin = GPIO_NUM_5;
constexpr gpio_num_t dataPin = GPIO_NUM_18;
// Physical terminal order R, G, B, warm white, cool white.
constexpr gpio_num_t pins[] = {GPIO_NUM_17, GPIO_NUM_16, GPIO_NUM_4, GPIO_NUM_15, GPIO_NUM_2};
constexpr auto speed = LEDC_LOW_SPEED_MODE;
spi_device_handle_t strip = nullptr;
DMA_ATTR wire::Buffer stripTx{};
Frame previous{};

esp_err_t sendStrip(const Pixels *pixels) {
    spi_transaction_t tx{};
    // The zero symbol is shared. Clear enough bytes for either previous format.
    tx.length = 8 * wire::encode(stripTx, pixels, pixels ? settings.pixels : maxPixels,
                                 settings.grb, !pixels || settings.rgbw);
    tx.tx_buffer = stripTx.data();
    return spi_device_transmit(strip, &tx);
}

esp_err_t checkBoard() {
    esp_chip_info_t chip{};
    esp_chip_info(&chip);
    ESP_RETURN_ON_FALSE(!(chip.features & CHIP_FEATURE_EMB_PSRAM), ESP_ERR_NOT_SUPPORTED,
                        tag, "Embedded PSRAM detected, cannot use GPIO16");
    uint32_t flash = 0;
    ESP_RETURN_ON_ERROR(esp_flash_get_physical_size(nullptr, &flash), tag, "Flash detection");
    ESP_RETURN_ON_FALSE(flash >= 8 * 1024 * 1024, ESP_ERR_INVALID_SIZE, tag, "8 MiB flash required");

    BoardIdentity::Words words{};
    ESP_RETURN_ON_ERROR(esp_efuse_read_block(EFUSE_BLK3, words.data(), 0, words.size() * 32),
                        tag, "Cannot check board revision");
    ESP_RETURN_ON_FALSE(board.decode(words), ESP_ERR_NOT_SUPPORTED,
                        tag, "Board revision does not match V1.5");
    if (!board.revisionKnown) ESP_LOGW(tag, "No factory revision, assuming V1.5");
    return ESP_OK;
}

esp_err_t initOutputs() {
    for (auto pin : pins) {
        ESP_RETURN_ON_ERROR(gpio_set_level(pin, 0), tag, "Initial low");
        ESP_RETURN_ON_ERROR(gpio_set_direction(pin, GPIO_MODE_OUTPUT), tag, "Analog GPIO");
    }
    gpio_config_t input{};
    input.pin_bit_mask = 1ULL << buttonPin;
    input.mode = GPIO_MODE_INPUT;
    input.pull_up_en = GPIO_PULLUP_ENABLE;
    ESP_RETURN_ON_ERROR(gpio_config(&input), tag, "SW3");

    // Keep CN2 attached to LEDC across profile changes. Tower roles only
    // use the two static endpoints of the 12-bit timer (0 and 4096).
    ledc_timer_config_t timer{};
    timer.speed_mode = speed;
    timer.duty_resolution = LEDC_TIMER_12_BIT;
    timer.timer_num = LEDC_TIMER_0;
    timer.freq_hz = 5000;
    timer.clk_cfg = LEDC_AUTO_CLK;
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), tag, "PWM timer");
    for (size_t i = 0; i < std::size(pins); ++i) {
        ledc_channel_config_t channel{};
        channel.gpio_num = pins[i];
        channel.speed_mode = speed;
        channel.channel = static_cast<ledc_channel_t>(i);
        channel.timer_sel = timer.timer_num;
        ESP_RETURN_ON_ERROR(ledc_channel_config(&channel), tag, "PWM channel");
    }
    spi_bus_config_t bus{};
    bus.mosi_io_num = dataPin;
    bus.miso_io_num = bus.sclk_io_num = bus.quadwp_io_num = bus.quadhd_io_num = -1;
    bus.max_transfer_sz = wire::capacity;
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), tag, "CN1 bus");
    spi_device_interface_config_t dev{};
    dev.clock_speed_hz = wire::clockHz;
    dev.spics_io_num = -1;
    dev.queue_size = 1;
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI2_HOST, &dev, &strip), tag, "CN1 device");
    return ESP_OK;
}

void shutdownLights() {
    for (size_t i = 0; i < std::size(pins); ++i) {
        ledc_stop(speed, static_cast<ledc_channel_t>(i), 0);
    }
    if (strip) sendStrip(nullptr);
}

esp_err_t writeFrame(const Frame &frame) {
    if (previous.levels != frame.levels) {
        // Only the main task writes LEDC. Remove old signals first.
        for (bool turnOn : {false, true}) {
            for (size_t i = 0; i < std::size(pins); ++i) {
                const auto level = frame.levels[i];
                if (level == previous.levels[i] || bool(level) != turnOn) continue;
                auto channel = static_cast<ledc_channel_t>(i);
                auto duty = level * (1u << LEDC_TIMER_12_BIT) / 255u;
                ESP_RETURN_ON_ERROR(ledc_set_duty(speed, channel, duty), tag, "CN2 duty");
                ESP_RETURN_ON_ERROR(ledc_update_duty(speed, channel), tag, "CN2 update");
            }
        }
        previous.levels = frame.levels;
    }
    if (previous.pixels != frame.pixels) {
        ESP_RETURN_ON_ERROR(sendStrip(&frame.pixels), tag, "CN1 refresh");
        previous.pixels = frame.pixels;
    }
    return ESP_OK;
}

std::atomic<bool> servicesReady{};
void services(void *) {
    if (startNetwork()) {
        if (!setup) startPrinter();
        if (startWeb()) servicesReady = true;
    }
    if (!servicesReady) boardFault();
    vTaskDelete(nullptr);
}
} // namespace

extern "C" void app_main() {
    if (checkBoard() != ESP_OK || initOutputs() != ESP_OK || !storageInit() ||
        sendStrip(nullptr) != ESP_OK) {
        ESP_LOGE(tag, "Initialization failed, no animation");
        boardFault();
        return;
    }
    ESP_LOGI(tag, "V1.5 | %u pixels | %u mA estimate | %s", settings.pixels,
             profile::stripBudgetMa, settings.analog ? modeName(settings.mode) : "analog disabled");
    const bool consoleReady = fcntl(STDIN_FILENO, F_SETFL, O_NONBLOCK) == 0;
    if (consoleReady) {
        ESP_LOGI(tag, "Serial: boot | toggle | light R G B %% | lightw R G B W %% | tower red/yellow/green | pwm R G B WW CW | analog off | off");
        ESP_LOGI(tag, "Tower buzzer: beep | beep 1/2/3 | beep off");
    } else {
        ESP_LOGW(tag, "Serial commands unavailable");
    }
    // Let the clear frame latch before transmitting the first animation frame.
    vTaskDelay(pdMS_TO_TICKS(2));
    Console console;
    Button button;
    const auto reset = esp_reset_reason();
    // Establish the interlock before the first frame, even before Wi-Fi starts.
    configurePrinter(printer);
    const bool animate = reset == ESP_RST_POWERON || reset == ESP_RST_EXT || reset == ESP_RST_SW;
    deferStrip = animate && printer.enabled && settings.stripMs;
    if (animate) lights.boot(nowMs(), !deferStrip);
    logLine("PandaLED V1.5 gestartet");
    if (xTaskCreate(services, "services", 6144, nullptr, 3, nullptr) != pdPASS) boardFault();
    Time heldSince = -1;
    bool confirmed = false;

    constexpr TickType_t period = pdMS_TO_TICKS(10);
    TickType_t lastWake = xTaskGetTickCount();
    while (true) {
        const Time now = nowMs();
        if (!confirmed && now > 5000 && servicesReady && networkReady()) {
            confirmBoot();
            confirmed = true;
        }
        if (!confirmed && now > 20000) {
            boardFault();
            confirmed = true;
        }
        std::unique_lock lock(control);
        if (clearPending) {
            // Latch an all-off frame even if another command was queued
            // immediately after a profile change.
            frame = {};
            previous.pixels = {};
            if (writeFrame(frame) != ESP_OK || sendStrip(nullptr) != ESP_OK) {
                shutdownLights();
                boardFault();
                return;
            }
            clearPending = false;
            vTaskDelay(pdMS_TO_TICKS(1));
        }
        down = gpio_get_level(buttonPin) == 0;
        if (!down) heldSince = -1;
        else if (heldSince < 0) heldSince = now;
        auto action = button.sample(down, now, settings);
        if (updating || restartAt) action = Action::None;
        if (!updating && !restartAt && heldSince >= 0 && now - heldSince >= 10000) {
            lock.unlock();
            if (!requestSetup()) logLine("Einrichtung nicht verfügbar", true);
            lock.lock();
            heldSince = now;
        }
        if (action == Action::Restart || (restartAt && now >= restartAt)) {
            shutdownLights();
            vTaskDelay(pdMS_TO_TICKS(10));
            esp_restart();
        }
        if (testUntil && now >= testUntil) {
            lights.off();
            testUntil = 0;
            dirty = true;
            logLine("Ausgangstest beendet");
        }
        if (!updating && !restartAt) {
            const auto prior = automation.lock;
            const auto timeline = printerTimeline(now);
            if (action != Action::None || now > 15000) deferStrip = false;
            if (deferStrip && timeline.lock != StripLock::AwaitStatus) {
                if (timeline.lock == StripLock::Free && !timeline.active && timeline.doorState == 0)
                    lights.startStripAnimation(now);
                deferStrip = false;
            }
            if (testUntil && settings.events.enabled && timeline.phase.alert() &&
                timeline.alertAt >= 0 && timeline.alertAt > testUntil - 20000) {
                lights.off();
                testUntil = 0;
                dirty = true;
            }
            dirty |= automation.tick(now, settings, timeline, lights, testUntil != 0);
            if (prior != automation.lock) {
                switch (automation.lock) {
                case StripLock::FirstLayer: logLine("WLED aus zum Schutz der ersten Schicht"); break;
                case StripLock::Inspecting: logLine("WLED aus während der Prüfung der ersten Schicht"); break;
                case StripLock::AwaitStatus: logLine("WLED wartet auf Druckerstatus"); break;
                case StripLock::Free: logLine("WLED freigegeben"); break;
                }
            }
        }
        if (action != Action::None) {
            if (testUntil) lights.off();
            testUntil = 0;
            ++presses;
            lastAction = "SW3";
            automation.manual(action != Action::ToggleAnalog, action != Action::ToggleStrip);
            if (action == Action::ToggleStrip && !lights.on())
                lights.light(settings.work, settings.brightness);
            else lights.act(action);
            dirty = true;
            logLine("SW3 betätigt");
        }
        if (consoleReady && !updating && !restartAt) {
            char data[32];
            const auto count = read(STDIN_FILENO, data, sizeof(data));
            for (int i = 0; i < count; ++i) {
                auto result = console.feed(data[i], lights, now);
                if (result == Console::Result::Applied) {
                    deferStrip = false;
                    automation.manual(console.affectsStrip(), console.affectsAnalog());
                    dirty = true;
                    testUntil = 0;
                    lastAction = "USB";
                    ESP_LOGI(tag, "OK");
                } else if (result == Console::Result::Rejected) {
                    ESP_LOGW(tag, "Command rejected: check syntax, output mode or active beep");
                }
            }
        }
        if (dirty || lights.animating()) {
            dirty = false;
            lights.render(nowMs(), frame, automation.blocked());
            if (writeFrame(frame) != ESP_OK) {
                shutdownLights();
                boardFault();
                return;
            }
            dark = updating;
        }
        lock.unlock();
        // Skip missed frames instead of sending back-to-back SPI transactions.
        if (xTaskGetTickCount() - lastWake + pdMS_TO_TICKS(2) >= period)
            lastWake = xTaskGetTickCount();
        xTaskDelayUntil(&lastWake, period);
    }
}
