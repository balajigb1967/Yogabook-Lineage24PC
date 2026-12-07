#include "FanCurve.h"

#include <array>

#include <android-base/logging.h>

#include "Sysfs.h"

namespace pc::power {
namespace {

constexpr char kHwmon[] = "/sys/class/hwmon";
constexpr char kCurveDriver[] = "asus_custom_fan_curve";
constexpr int kPoints = 8;
// asus-wmi: 1 runs the custom curve, 2 puts the firmware's curve of the current profile back.
constexpr char kCustom[] = "1";
constexpr char kFirmware[] = "2";

struct CurveValues {
    FanCurve curve;
    const char* name;
    // Eight points: temperature in degrees Celsius, fan duty from 0 to 255.
    std::array<int, kPoints> temps;
    std::array<int, kPoints> duty;
};

const std::array<CurveValues, 3>& curveTable() {
    static const std::array<CurveValues, 3> table = {{
            {FanCurve::kAuto, "auto", {}, {}},
            // Quiet: fans off up to 45 degrees, slow until 70, full only near the limit.
            {FanCurve::kQuiet, "quiet", {35, 45, 55, 62, 70, 78, 86, 95}, {0, 0, 40, 64, 90, 128, 180, 255}},
            // Cool: fans early and fast, for long loads.
            {FanCurve::kCool, "cool", {30, 40, 50, 58, 65, 72, 80, 90}, {50, 70, 100, 128, 160, 200, 235, 255}},
    }};
    return table;
}

const CurveValues& valuesOf(FanCurve curve) {
    for (const CurveValues& values : curveTable()) {
        if (values.curve == curve) return values;
    }
    return curveTable()[0];
}

std::string curveDevice() {
    for (const std::string& hwmon : listDir(kHwmon)) {
        const std::string dir = std::string(kHwmon) + "/" + hwmon;
        if (readValue(dir + "/name") == kCurveDriver) return dir;
    }
    return "";
}

// pwm1 is the CPU fan, pwm2 the GPU's, pwm3 a third one where the laptop has it.
std::vector<std::string> fans(const std::string& device) {
    std::vector<std::string> found;
    for (int fan = 1; fan <= 3; fan++) {
        const std::string pwm = device + "/pwm" + std::to_string(fan);
        if (exists(pwm + "_enable")) found.push_back(pwm);
    }
    return found;
}

void writeCurve(const std::string& pwm, const CurveValues& values) {
    for (int point = 0; point < kPoints; point++) {
        const std::string prefix = pwm + "_auto_point" + std::to_string(point + 1);
        writeValue(prefix + "_temp", std::to_string(values.temps[point]));
        writeValue(prefix + "_pwm", std::to_string(values.duty[point]));
    }
    writeValue(pwm + "_enable", kCustom);
}

}  // namespace

const char* fanCurveName(FanCurve curve) {
    return valuesOf(curve).name;
}

FanCurve parseFanCurve(const std::string& name) {
    for (const CurveValues& values : curveTable()) {
        if (name == values.name) return values.curve;
    }
    return FanCurve::kAuto;
}

bool hasFanCurves() {
    const std::string device = curveDevice();
    return !device.empty() && !fans(device).empty();
}

void applyFanCurve(FanCurve curve) {
    const std::string device = curveDevice();
    if (device.empty()) return;
    const CurveValues& values = valuesOf(curve);
    LOG(INFO) << "fan curve " << values.name;
    for (const std::string& pwm : fans(device)) {
        if (curve == FanCurve::kAuto) {
            writeValue(pwm + "_enable", kFirmware);
            continue;
        }
        writeCurve(pwm, values);
    }
}

}  // namespace pc::power
