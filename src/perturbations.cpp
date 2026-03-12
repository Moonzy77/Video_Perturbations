#include "videonoise.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

namespace videonoise {
namespace {

constexpr double kPi = 3.1415926535897932384626433832795;

// Ограничивает значение диапазоном байта изображения.
uint8_t clamp_u8(double value) {
    if (value < 0.0) {
        return 0;
    }
    if (value > 255.0) {
        return 255;
    }
    return static_cast<uint8_t>(std::lround(value));
}

// Строит одномерное гауссово ядро для двухпроходного blur.
std::vector<double> make_gaussian_kernel(double sigma) {
    if (sigma <= 0.0) {
        sigma = 0.1;
    }

    const int radius = static_cast<int>(std::ceil(3.0 * sigma));
    const int kernel_size = 2 * radius + 1;
    std::vector<double> kernel(kernel_size);

    double sum = 0.0;
    const double inv_2_sigma_sq = 1.0 / (2.0 * sigma * sigma);

    for (int offset = -radius; offset <= radius; ++offset) {
        const double weight = std::exp(-(offset * offset) * inv_2_sigma_sq);
        kernel[offset + radius] = weight;
        sum += weight;
    }

    for (double& weight : kernel) {
        weight /= sum;
    }

    return kernel;
}

// Размывает RGB-кадр separable-гауссовым фильтром.
void gaussian_blur_rgb(uint8_t* frame, int width, int height, double sigma) {
    const std::vector<double> kernel = make_gaussian_kernel(sigma);
    const int radius = static_cast<int>((kernel.size() - 1) / 2);
    std::vector<uint8_t> temp(static_cast<size_t>(width) * height * 3);

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            for (int channel = 0; channel < 3; ++channel) {
                double acc = 0.0;

                for (int offset = -radius; offset <= radius; ++offset) {
                    const int sample_x = std::clamp(x + offset, 0, width - 1);
                    const size_t index = (static_cast<size_t>(y) * width + sample_x) * 3 + channel;
                    acc += kernel[offset + radius] * frame[index];
                }

                temp[(static_cast<size_t>(y) * width + x) * 3 + channel] = clamp_u8(acc);
            }
        }
    }

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            for (int channel = 0; channel < 3; ++channel) {
                double acc = 0.0;

                for (int offset = -radius; offset <= radius; ++offset) {
                    const int sample_y = std::clamp(y + offset, 0, height - 1);
                    const size_t index = (static_cast<size_t>(sample_y) * width + x) * 3 + channel;
                    acc += kernel[offset + radius] * temp[index];
                }

                frame[(static_cast<size_t>(y) * width + x) * 3 + channel] = clamp_u8(acc);
            }
        }
    }
}

// Добавляет аддитивный гауссов шум ко всем каналам кадра.
void add_gaussian_noise(uint8_t* frame, size_t bytes, std::mt19937_64& rng, double sigma) {
    if (sigma <= 0.0) {
        return;
    }

    std::normal_distribution<double> distribution(0.0, sigma);
    for (size_t i = 0; i < bytes; ++i) {
        frame[i] = clamp_u8(frame[i] + distribution(rng));
    }
}

// С вероятностью p заменяет пиксель на чисто черный или белый.
void add_salt_pepper(uint8_t* frame, int width, int height, std::mt19937_64& rng, double probability) {
    probability = std::clamp(probability, 0.0, 1.0);
    if (probability <= 0.0) {
        return;
    }

    std::uniform_real_distribution<double> trigger(0.0, 1.0);
    std::bernoulli_distribution pick_white(0.5);
    const size_t bytes = static_cast<size_t>(width) * height * 3;

    for (size_t i = 0; i < bytes; i += 3) {
        if (trigger(rng) < probability) {
            const uint8_t value = pick_white(rng) ? 255 : 0;
            frame[i + 0] = value;
            frame[i + 1] = value;
            frame[i + 2] = value;
        }
    }
}

// Добавляет мультипликативный speckle noise к каждому каналу.
void add_speckle(uint8_t* frame, size_t bytes, std::mt19937_64& rng, double sigma) {
    if (sigma <= 0.0) {
        return;
    }

    std::normal_distribution<double> distribution(0.0, sigma);
    for (size_t i = 0; i < bytes; ++i) {
        const double noise = distribution(rng);
        frame[i] = clamp_u8(frame[i] + frame[i] * noise);
    }
}

// Приближает shot noise через нормальное распределение с дисперсией Пуассона.
void add_poisson_approx(uint8_t* frame, size_t bytes, std::mt19937_64& rng, double scale) {
    if (scale <= 0.0) {
        scale = 1.0;
    }

    std::normal_distribution<double> distribution(0.0, 1.0);
    for (size_t i = 0; i < bytes; ++i) {
        const double intensity = frame[i];
        const double lambda = scale * intensity;
        const double sample = lambda + std::sqrt(std::max(lambda, 0.0)) * distribution(rng);
        frame[i] = clamp_u8(sample / scale);
    }
}

// Сводит каждый канал к ограниченному числу уровней.
void color_quantize(uint8_t* frame, size_t bytes, int levels) {
    levels = std::clamp(levels, 2, 256);
    const double step = 255.0 / (levels - 1);

    for (size_t i = 0; i < bytes; ++i) {
        frame[i] = clamp_u8(std::round(frame[i] / step) * step);
    }
}

// Случайно повышает или понижает яркость целого кадра.
void random_brightness(uint8_t* frame, size_t bytes, std::mt19937_64& rng, double max_fraction) {
    max_fraction = std::clamp(max_fraction, 0.0, 2.0);
    std::uniform_real_distribution<double> distribution(-max_fraction, max_fraction);
    const double delta = distribution(rng) * 255.0;

    for (size_t i = 0; i < bytes; ++i) {
        frame[i] = clamp_u8(frame[i] + delta);
    }
}

// Меняет яркость и контраст кадра одной случайной парой коэффициентов.
void exposure_variation(
    uint8_t* frame,
    size_t bytes,
    std::mt19937_64& rng,
    double brightness_fraction,
    double contrast_fraction
) {
    brightness_fraction = std::clamp(brightness_fraction, 0.0, 2.0);
    contrast_fraction = std::clamp(contrast_fraction, 0.0, 2.0);

    std::uniform_real_distribution<double> brightness_dist(-brightness_fraction, brightness_fraction);
    std::uniform_real_distribution<double> contrast_dist(-contrast_fraction, contrast_fraction);

    const double beta = brightness_dist(rng) * 255.0;
    const double alpha = 1.0 + contrast_dist(rng);

    for (size_t i = 0; i < bytes; ++i) {
        frame[i] = clamp_u8(alpha * frame[i] + beta);
    }
}

// Размывает кадр вдоль прямой с заданным углом.
void motion_blur_rgb(uint8_t* frame, int width, int height, int kernel_size, double angle_deg) {
    if (kernel_size < 3) {
        return;
    }
    if (kernel_size % 2 == 0) {
        ++kernel_size;
    }

    const int radius = kernel_size / 2;
    const double angle_rad = angle_deg * kPi / 180.0;
    const double dx = std::cos(angle_rad);
    const double dy = std::sin(angle_rad);

    std::vector<uint8_t> source(frame, frame + static_cast<size_t>(width) * height * 3);

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            for (int channel = 0; channel < 3; ++channel) {
                double acc = 0.0;
                int samples = 0;

                for (int offset = -radius; offset <= radius; ++offset) {
                    const int sample_x = static_cast<int>(std::lround(x + offset * dx));
                    const int sample_y = static_cast<int>(std::lround(y + offset * dy));
                    if (sample_x < 0 || sample_x >= width || sample_y < 0 || sample_y >= height) {
                        continue;
                    }

                    acc += source[(static_cast<size_t>(sample_y) * width + sample_x) * 3 + channel];
                    ++samples;
                }

                if (samples == 0) {
                    samples = 1;
                }

                frame[(static_cast<size_t>(y) * width + x) * 3 + channel] = clamp_u8(acc / samples);
            }
        }
    }
}

// Смещает строки кадра по синусоиде для имитации rolling shutter.
void rolling_shutter(uint8_t* frame, int width, int height, int amplitude_px, double frequency, int64_t frame_idx) {
    amplitude_px = std::max(0, amplitude_px);
    if (amplitude_px == 0) {
        return;
    }

    std::vector<uint8_t> source(frame, frame + static_cast<size_t>(width) * height * 3);

    for (int y = 0; y < height; ++y) {
        const double phase = static_cast<double>(y) / std::max(1, height - 1);
        const double shift_float = amplitude_px * std::sin(2.0 * kPi * (frequency * frame_idx + phase));
        const int shift = static_cast<int>(std::lround(shift_float));

        for (int x = 0; x < width; ++x) {
            const int sample_x = x + shift;
            const size_t dst = (static_cast<size_t>(y) * width + x) * 3;

            if (sample_x < 0 || sample_x >= width) {
                frame[dst + 0] = 0;
                frame[dst + 1] = 0;
                frame[dst + 2] = 0;
                continue;
            }

            const size_t src = (static_cast<size_t>(y) * width + sample_x) * 3;
            frame[dst + 0] = source[src + 0];
            frame[dst + 1] = source[src + 1];
            frame[dst + 2] = source[src + 2];
        }
    }
}

// Переносит кадр на фиксированное смещение, обнуляя выход за границы.
void translate_frame(uint8_t* frame, int width, int height, int dx, int dy) {
    if (dx == 0 && dy == 0) {
        return;
    }

    std::vector<uint8_t> source(frame, frame + static_cast<size_t>(width) * height * 3);

    for (int y = 0; y < height; ++y) {
        const int sample_y = y - dy;
        for (int x = 0; x < width; ++x) {
            const int sample_x = x - dx;
            const size_t dst = (static_cast<size_t>(y) * width + x) * 3;

            if (sample_x < 0 || sample_x >= width || sample_y < 0 || sample_y >= height) {
                frame[dst + 0] = 0;
                frame[dst + 1] = 0;
                frame[dst + 2] = 0;
                continue;
            }

            const size_t src = (static_cast<size_t>(sample_y) * width + sample_x) * 3;
            frame[dst + 0] = source[src + 0];
            frame[dst + 1] = source[src + 1];
            frame[dst + 2] = source[src + 2];
        }
    }
}

// Добавляет случайное смещение кадра, имитируя тряску камеры.
void camera_shake(uint8_t* frame, int width, int height, std::mt19937_64& rng, int amplitude_px) {
    amplitude_px = std::max(0, amplitude_px);
    if (amplitude_px == 0) {
        return;
    }

    std::normal_distribution<double> distribution(0.0, amplitude_px / 2.0);
    const auto clamp_shift = [amplitude_px](double value) {
        return std::clamp(value, -static_cast<double>(amplitude_px), static_cast<double>(amplitude_px));
    };

    const int dx = static_cast<int>(std::lround(clamp_shift(distribution(rng))));
    const int dy = static_cast<int>(std::lround(clamp_shift(distribution(rng))));
    translate_frame(frame, width, height, dx, dy);
}

// Применяет простую радиальную модель линзовых искажений.
void lens_distortion(uint8_t* frame, int width, int height, double k1, double k2) {
    std::vector<uint8_t> source(frame, frame + static_cast<size_t>(width) * height * 3);

    const double cx = (width - 1) / 2.0;
    const double cy = (height - 1) / 2.0;
    const double inv_cx = (cx == 0.0) ? 0.0 : 1.0 / cx;
    const double inv_cy = (cy == 0.0) ? 0.0 : 1.0 / cy;

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const double nx = (x - cx) * inv_cx;
            const double ny = (y - cy) * inv_cy;
            const double r2 = nx * nx + ny * ny;
            const double factor = 1.0 + k1 * r2 + k2 * r2 * r2;

            const double sample_x = cx + nx * factor * cx;
            const double sample_y = cy + ny * factor * cy;
            const int ix = static_cast<int>(std::lround(sample_x));
            const int iy = static_cast<int>(std::lround(sample_y));
            const size_t dst = (static_cast<size_t>(y) * width + x) * 3;

            if (ix < 0 || ix >= width || iy < 0 || iy >= height) {
                frame[dst + 0] = 0;
                frame[dst + 1] = 0;
                frame[dst + 2] = 0;
                continue;
            }

            const size_t src = (static_cast<size_t>(iy) * width + ix) * 3;
            frame[dst + 0] = source[src + 0];
            frame[dst + 1] = source[src + 1];
            frame[dst + 2] = source[src + 2];
        }
    }
}

// Затемняет края кадра плавной радиальной маской.
void vignetting(uint8_t* frame, int width, int height, double strength) {
    strength = std::clamp(strength, 0.0, 1.0);
    if (strength <= 0.0) {
        return;
    }

    const double cx = (width - 1) / 2.0;
    const double cy = (height - 1) / 2.0;
    const double inv_cx = (cx == 0.0) ? 0.0 : 1.0 / cx;
    const double inv_cy = (cy == 0.0) ? 0.0 : 1.0 / cy;

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const double nx = (x - cx) * inv_cx;
            const double ny = (y - cy) * inv_cy;
            const double r2 = (nx * nx + ny * ny) / 2.0;
            const double factor = std::clamp(1.0 - strength * r2, 0.0, 1.0);
            const size_t index = (static_cast<size_t>(y) * width + x) * 3;

            frame[index + 0] = clamp_u8(frame[index + 0] * factor);
            frame[index + 1] = clamp_u8(frame[index + 1] * factor);
            frame[index + 2] = clamp_u8(frame[index + 2] * factor);
        }
    }
}

// Сдвигает красный и синий каналы в разные стороны относительно зеленого.
void chromatic_aberration(uint8_t* frame, int width, int height, int dx, int dy) {
    if (dx == 0 && dy == 0) {
        return;
    }

    std::vector<uint8_t> source(frame, frame + static_cast<size_t>(width) * height * 3);

    const auto sample = [&](int x, int y, int channel) -> uint8_t {
        if (x < 0 || x >= width || y < 0 || y >= height) {
            return 0;
        }
        return source[(static_cast<size_t>(y) * width + x) * 3 + channel];
    };

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const uint8_t red = sample(x + dx, y + dy, 0);
            const uint8_t green = sample(x, y, 1);
            const uint8_t blue = sample(x - dx, y - dy, 2);
            const size_t dst = (static_cast<size_t>(y) * width + x) * 3;

            frame[dst + 0] = red;
            frame[dst + 1] = green;
            frame[dst + 2] = blue;
        }
    }
}

} // namespace

// Диспетчеризует нужный тип искажения для одного кадра.
void apply_perturbation(
    PerturbType type,
    unsigned char* rgb24,
    int width,
    int height,
    uint64_t seed_for_frame_rng,
    const Params& params,
    int64_t frame_idx
) {
    std::mt19937_64 rng(seed_for_frame_rng);
    uint8_t* frame = reinterpret_cast<uint8_t*>(rgb24);
    const size_t bytes = static_cast<size_t>(width) * height * 3;

    switch (type) {
        case PerturbType::GaussianBlur:
            gaussian_blur_rgb(frame, width, height, params.blur_sigma);
            break;
        case PerturbType::SaltPepperNoise:
            add_salt_pepper(frame, width, height, rng, params.sp_prob);
            break;
        case PerturbType::LowBitrateCompression:
            break;
        case PerturbType::GaussianNoise:
            add_gaussian_noise(frame, bytes, rng, params.gauss_sigma);
            break;
        case PerturbType::PoissonNoise:
            add_poisson_approx(frame, bytes, rng, params.poisson_scale);
            break;
        case PerturbType::SpeckleNoise:
            add_speckle(frame, bytes, rng, params.speckle_sigma);
            break;
        case PerturbType::ColorQuantization:
            color_quantize(frame, bytes, params.quant_levels);
            break;
        case PerturbType::RandomBrightness:
            random_brightness(frame, bytes, rng, params.brightness_max);
            break;
        case PerturbType::MotionBlur:
            motion_blur_rgb(frame, width, height, params.motion_ksize, params.motion_angle_deg);
            break;
        case PerturbType::RollingShutter:
            rolling_shutter(frame, width, height, params.rolling_amp_px, params.rolling_freq, frame_idx);
            break;
        case PerturbType::CameraShake:
            camera_shake(frame, width, height, rng, params.shake_amp_px);
            break;
        case PerturbType::LensDistortion:
            lens_distortion(frame, width, height, params.k1, params.k2);
            break;
        case PerturbType::Vignetting:
            vignetting(frame, width, height, params.vign_strength);
            break;
        case PerturbType::ExposureVariation:
            exposure_variation(frame, bytes, rng, params.exp_brightness, params.exp_contrast);
            break;
        case PerturbType::ChromaticAberration:
            chromatic_aberration(frame, width, height, params.ca_dx, params.ca_dy);
            break;
    }
}

} // namespace videonoise
