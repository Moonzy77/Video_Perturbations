#pragma once

#include <cstdint>
#include <string>

namespace videonoise {

// Доступные типы искажений.
enum class PerturbType : int {
    GaussianBlur = 1,
    SaltPepperNoise = 2,
    LowBitrateCompression = 3,
    GaussianNoise = 4,
    PoissonNoise = 5,
    SpeckleNoise = 6,
    ColorQuantization = 7,
    RandomBrightness = 8,
    MotionBlur = 9,
    RollingShutter = 10,
    CameraShake = 11,
    LensDistortion = 12,
    Vignetting = 13,
    ExposureVariation = 14,
    ChromaticAberration = 15
};

// Параметры эффектов и кодирования.
struct Params {
    // Параметры генератора случайных чисел.
    uint64_t seed = 0;
    bool random_seed = false;

    // Параметр качества H.264.
    int crf = 23;

    double blur_sigma = 2.0;
    double sp_prob = 0.01;
    double gauss_sigma = 10.0;
    double poisson_scale = 1.0;
    double speckle_sigma = 0.10;
    int quant_levels = 16;
    double brightness_max = 0.15;
    int motion_ksize = 9;
    double motion_angle_deg = 0.0;
    int rolling_amp_px = 8;
    double rolling_freq = 0.02;
    int shake_amp_px = 8;
    double k1 = -0.2;
    double k2 = 0.0;
    double vign_strength = 0.5;
    double exp_brightness = 0.12;
    double exp_contrast = 0.15;
    int ca_dx = 3;
    int ca_dy = 0;
    int bitrate_kbps = 500;
    int crf_low = 35;
};

// Полный набор CLI-опций.
struct Options {
    std::string in_path;
    std::string out_path;

    bool menu = false;
    bool help = false;

    bool type_set = false;
    PerturbType type = PerturbType::GaussianBlur;

    Params params;
};

// Запускает полный CLI-сценарий.
int run(int argc, char** argv);

// Поддерживает номер, алиасы и полные имена.
PerturbType parse_type(const std::string& s);

// Обрабатывает входной MP4 и сохраняет результат.
void process_video(const Options& opt);

// Применяет выбранное искажение к одному RGB-кадру.
void apply_perturbation(
    PerturbType type,
    unsigned char* rgb24,
    int width,
    int height,
    uint64_t seed_for_frame_rng,
    const Params& params,
    int64_t frame_idx
);

}
