#pragma once

#include <cstdint>
#include <string>

namespace videonoise {

// Доступные типы искажений видео.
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

// Параметры искажений и кодирования результата.
struct Params {
    // Параметры генератора случайных чисел.
    uint64_t seed = 0;
    bool random_seed = false;

    // Параметры кодирования H.264: меньшее значение дает лучшее качество.
    int crf = 23;

    // 1) Gaussian Blur.
    double blur_sigma = 2.0;

    // 2) Salt and Pepper Noise: вероятность замены пикселя на 0 или 255.
    double sp_prob = 0.01;

    // 4) Gaussian Noise.
    double gauss_sigma = 10.0;

    // 5) Poisson Noise: приближение с lambda = poisson_scale * intensity.
    double poisson_scale = 1.0;

    // 6) Speckle Noise: мультипликативный шум.
    double speckle_sigma = 0.10;

    // 7) Color Quantization: число уровней на канал.
    int quant_levels = 16;

    // 8) Random Brightness: максимальный сдвиг как доля от 255.
    double brightness_max = 0.15;

    // 9) Motion Blur.
    int motion_ksize = 9;
    double motion_angle_deg = 0.0;

    // 10) Rolling Shutter.
    int rolling_amp_px = 8;
    double rolling_freq = 0.02;

    // 11) Camera Shake.
    int shake_amp_px = 8;

    // 12) Lens Distortion.
    double k1 = -0.2;
    double k2 = 0.0;

    // 13) Vignetting.
    double vign_strength = 0.5;

    // 14) Exposure Variation.
    double exp_brightness = 0.12;
    double exp_contrast = 0.15;

    // 15) Chromatic Aberration.
    int ca_dx = 3;
    int ca_dy = 0;

    // 3) Low Bitrate Compression: режим FFmpeg без покадровой обработки.
    int bitrate_kbps = 500;
    int crf_low = 35;
};

// Полный набор CLI-опций запуска.
struct Options {
    std::string in_path;
    std::string out_path;

    bool menu = false;
    bool help = false;

    bool type_set = false;
    PerturbType type = PerturbType::GaussianBlur;

    Params params;
};

// Запускает полный CLI-сценарий приложения.
int run(int argc, char** argv);

// Разбирает значение --type по номеру, ключу или человекочитаемому имени.
PerturbType parse_type(const std::string& s);

// Обрабатывает входной MP4, применяет искажение и сохраняет результат в MP4.
void process_video(const Options& opt);

// Применяет выбранное искажение к одному кадру RGB24.
void apply_perturbation(
    PerturbType type,
    unsigned char* rgb24,
    int width,
    int height,
    uint64_t seed_for_frame_rng,
    const Params& params,
    int64_t frame_idx
);

} // namespace videonoise
