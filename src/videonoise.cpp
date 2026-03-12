#include "videonoise.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include <opencv2/opencv.hpp>

#if defined(__unix__) || defined(__APPLE__)
#include <signal.h>
#include <sys/wait.h>
#endif

namespace fs = std::filesystem;

namespace videonoise {
namespace {

// Безопасно экранирует путь для передачи в shell-команду.
std::string shell_quote(const std::string& value) {
    std::string quoted;
    quoted.reserve(value.size() + 2);
    quoted.push_back('\'');

    for (char ch : value) {
        if (ch == '\'') {
            quoted += "'\\''";
        } else {
            quoted.push_back(ch);
        }
    }

    quoted.push_back('\'');
    return quoted;
}

// Запускает внешнюю команду и возвращает ее код завершения.
int run_system(const std::string& command) {
    const int rc = std::system(command.c_str());
    if (rc == -1) {
        return -1;
    }

#ifndef _WIN32
    if (WIFEXITED(rc)) {
        return WEXITSTATUS(rc);
    }
#endif

    return rc;
}

// Проверяет, что ffmpeg и ffprobe доступны в PATH.
void ensure_ffmpeg_available() {
    const int ffmpeg_rc = run_system("ffmpeg -version > /dev/null 2>&1");
    const int ffprobe_rc = run_system("ffprobe -version > /dev/null 2>&1");

    if (ffmpeg_rc != 0 || ffprobe_rc != 0) {
        throw std::runtime_error("ffmpeg/ffprobe not found in PATH. Install via: brew install ffmpeg");
    }
}

// Нормализует произвольную строку в ключ вида snake_case.
std::string normalize_type_key(const std::string& raw) {
    std::string normalized;
    normalized.reserve(raw.size());

    const auto push_underscore = [&normalized]() {
        if (!normalized.empty() && normalized.back() != '_') {
            normalized.push_back('_');
        }
    };

    for (unsigned char ch : raw) {
        const char lower = static_cast<char>(std::tolower(ch));
        if ((lower >= 'a' && lower <= 'z') || (lower >= '0' && lower <= '9')) {
            normalized.push_back(lower);
        } else if (lower == ' ' || lower == '-' || lower == '_' || lower == '/') {
            push_underscore();
        }
    }

    while (!normalized.empty() && normalized.front() == '_') {
        normalized.erase(normalized.begin());
    }
    while (!normalized.empty() && normalized.back() == '_') {
        normalized.pop_back();
    }

    std::string compact;
    compact.reserve(normalized.size());
    for (char ch : normalized) {
        if (ch == '_' && !compact.empty() && compact.back() == '_') {
            continue;
        }
        compact.push_back(ch);
    }

    return compact;
}

// Переводит расширение файла к нижнему регистру для сравнения.
std::string normalized_extension(const fs::path& path) {
    std::string extension = path.extension().string();
    std::transform(
        extension.begin(),
        extension.end(),
        extension.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); }
    );
    return extension;
}

// Проверяет, что путь указывает именно на MP4-файл.
bool has_mp4_extension(const fs::path& path) {
    return normalized_extension(path) == ".mp4";
}

// Валидирует входной путь: проект принимает только MP4.
void validate_input_path(const std::string& input_path) {
    if (!has_mp4_extension(fs::path(input_path))) {
        throw std::runtime_error("Only MP4 input is supported: " + input_path);
    }
}

// Нормализует выходной путь и запрещает любые контейнеры, кроме MP4.
void normalize_output_path(Options& options) {
    const fs::path output_path(options.out_path);
    if (output_path.extension().empty()) {
        options.out_path += ".mp4";
        return;
    }

    if (!has_mp4_extension(output_path)) {
        throw std::runtime_error("Only MP4 output is supported: " + options.out_path);
    }
}

// Печатает справку по аргументам командной строки.
void print_help() {
    std::cout <<
R"HELP(
videonoise — 15 видео-искажений (Table 11 ArEnAV)

Usage:
  videonoise --in <input.mp4> --out <output.mp4> --type <name|1..15> [params]
  videonoise --menu

Global:
  --seed <uint64>    deterministic RNG (default 0)
  --random-seed      non-deterministic RNG
  --crf <0..51>      output H.264 CRF (default 23) (used only in low_bitrate)

Params:
  --sigma <float>        blur/noise/speckle sigma
  --p <float>            salt&pepper probability (0..1)
  --scale <float>        poisson scale
  --levels <int>         color quantization levels (2..256)
  --max <float>          random brightness max fraction
  --ksize <int>          motion blur kernel size (odd)
  --angle <float>        motion blur angle in degrees
  --amp <int>            rolling shutter or camera shake amplitude
  --freq <float>         rolling shutter frequency
  --k1 <float> --k2 <float>   lens distortion coefficients
  --strength <float>     vignetting strength (0..1)
  --brightness <float> --contrast <float>  exposure variation
  --dx <int> --dy <int>  chromatic aberration shifts
  --bitrate <int>        low bitrate kbps (default 500)
  --crf_low <int>        low bitrate CRF (default 35)
)HELP";
}

// Печатает интерактивное меню выбора искажения.
void print_menu() {
    std::cout << "Выбери тип искажения (1..15):\n"
              << "  1) Gaussian Blur\n"
              << "  2) Salt and Pepper Noise\n"
              << "  3) Low Bitrate Compression\n"
              << "  4) Gaussian Noise\n"
              << "  5) Poisson Noise (Shot Noise)\n"
              << "  6) Speckle Noise\n"
              << "  7) Color Quantization\n"
              << "  8) Random Brightness\n"
              << "  9) Motion Blur\n"
              << " 10) Rolling Shutter\n"
              << " 11) Camera Shake\n"
              << " 12) Lens Distortion\n"
              << " 13) Vignetting\n"
              << " 14) Exposure Variation\n"
              << " 15) Chromatic Aberration\n";
}

// Считывает одну строку из stdin с подсказкой.
std::string ask_line(const std::string& prompt) {
    std::cout << prompt;
    std::string value;
    std::getline(std::cin, value);
    return value;
}

// Проверяет, что строку можно интерпретировать как число.
bool is_number(const std::string& value) {
    if (value.empty()) {
        return false;
    }

    char* end = nullptr;
    (void)std::strtod(value.c_str(), &end);
    return end != nullptr && *end == '\0';
}

// Формирует путь к временному MP4 без аудио.
fs::path make_tmp_path(const fs::path& out_path) {
    fs::path tmp_path = out_path;
    tmp_path += ".tmp_video_only.mp4";
    return tmp_path;
}

// Заполняет недостающие параметры через интерактивный ввод.
void interactive_fill(Options& options) {
    print_menu();

    while (true) {
        const std::string type_raw = ask_line("Тип (1..15): ");
        if (type_raw.empty()) {
            continue;
        }

        try {
            options.type = parse_type(type_raw);
            options.type_set = true;
            break;
        } catch (...) {
            std::cout << "Неверный тип. Попробуй ещё раз.\n";
        }
    }

    if (options.in_path.empty()) {
        while (true) {
            const std::string value = ask_line("Путь до входного видео (mp4): ");
            if (!value.empty()) {
                options.in_path = value;
                break;
            }
        }
    }

    if (options.out_path.empty()) {
        while (true) {
            const std::string value = ask_line("Путь для сохранения (mp4): ");
            if (!value.empty()) {
                options.out_path = value;
                break;
            }
        }
    }

    switch (options.type) {
        case PerturbType::GaussianBlur: {
            const std::string value = ask_line("sigma (default 2.0): ");
            if (is_number(value)) {
                options.params.blur_sigma = std::stod(value);
            }
            break;
        }
        case PerturbType::SaltPepperNoise: {
            const std::string value = ask_line("p (0..1, default 0.01): ");
            if (is_number(value)) {
                options.params.sp_prob = std::stod(value);
            }
            break;
        }
        case PerturbType::LowBitrateCompression: {
            const std::string bitrate = ask_line("bitrate kbps (default 500; 0=use crf_low): ");
            if (is_number(bitrate)) {
                options.params.bitrate_kbps = std::stoi(bitrate);
            }

            const std::string crf_low = ask_line("crf_low (0..51, default 35): ");
            if (is_number(crf_low)) {
                options.params.crf_low = std::stoi(crf_low);
            }
            break;
        }
        case PerturbType::GaussianNoise: {
            const std::string value = ask_line("sigma (default 10.0): ");
            if (is_number(value)) {
                options.params.gauss_sigma = std::stod(value);
            }
            break;
        }
        case PerturbType::PoissonNoise: {
            const std::string value = ask_line("scale (default 1.0): ");
            if (is_number(value)) {
                options.params.poisson_scale = std::stod(value);
            }
            break;
        }
        case PerturbType::SpeckleNoise: {
            const std::string value = ask_line("sigma (default 0.10): ");
            if (is_number(value)) {
                options.params.speckle_sigma = std::stod(value);
            }
            break;
        }
        case PerturbType::ColorQuantization: {
            const std::string value = ask_line("levels (2..256, default 16): ");
            if (is_number(value)) {
                options.params.quant_levels = std::stoi(value);
            }
            break;
        }
        case PerturbType::RandomBrightness: {
            const std::string value = ask_line("max (fraction, default 0.15): ");
            if (is_number(value)) {
                options.params.brightness_max = std::stod(value);
            }
            break;
        }
        case PerturbType::MotionBlur: {
            const std::string ksize = ask_line("ksize (odd, default 9): ");
            if (is_number(ksize)) {
                options.params.motion_ksize = std::stoi(ksize);
            }

            const std::string angle = ask_line("angle deg (default 0): ");
            if (is_number(angle)) {
                options.params.motion_angle_deg = std::stod(angle);
            }
            break;
        }
        case PerturbType::RollingShutter: {
            const std::string amplitude = ask_line("amp px (default 8): ");
            if (is_number(amplitude)) {
                options.params.rolling_amp_px = std::stoi(amplitude);
            }

            const std::string frequency = ask_line("freq (default 0.02): ");
            if (is_number(frequency)) {
                options.params.rolling_freq = std::stod(frequency);
            }
            break;
        }
        case PerturbType::CameraShake: {
            const std::string amplitude = ask_line("amp px (default 8): ");
            if (is_number(amplitude)) {
                options.params.shake_amp_px = std::stoi(amplitude);
            }
            break;
        }
        case PerturbType::LensDistortion: {
            const std::string k1 = ask_line("k1 (default -0.2): ");
            if (is_number(k1)) {
                options.params.k1 = std::stod(k1);
            }

            const std::string k2 = ask_line("k2 (default 0.0): ");
            if (is_number(k2)) {
                options.params.k2 = std::stod(k2);
            }
            break;
        }
        case PerturbType::Vignetting: {
            const std::string value = ask_line("strength (0..1, default 0.5): ");
            if (is_number(value)) {
                options.params.vign_strength = std::stod(value);
            }
            break;
        }
        case PerturbType::ExposureVariation: {
            const std::string brightness = ask_line("brightness frac (default 0.12): ");
            if (is_number(brightness)) {
                options.params.exp_brightness = std::stod(brightness);
            }

            const std::string contrast = ask_line("contrast frac (default 0.15): ");
            if (is_number(contrast)) {
                options.params.exp_contrast = std::stod(contrast);
            }
            break;
        }
        case PerturbType::ChromaticAberration: {
            const std::string dx = ask_line("dx (default 3): ");
            if (is_number(dx)) {
                options.params.ca_dx = std::stoi(dx);
            }

            const std::string dy = ask_line("dy (default 0): ");
            if (is_number(dy)) {
                options.params.ca_dy = std::stoi(dy);
            }
            break;
        }
    }

    const std::string seed = ask_line("seed (empty=0, 'r'=random): ");
    if (seed == "r" || seed == "R") {
        options.params.random_seed = true;
    } else if (is_number(seed)) {
        options.params.seed = std::stoull(seed);
        options.params.random_seed = false;
    } else {
        options.params.random_seed = false;
    }
}

// Разбирает аргументы командной строки в структуру Options.
Options parse_args(int argc, char** argv) {
    Options options;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const auto need_value = [&](const char* name) -> std::string {
            if (i + 1 >= argc) {
                throw std::runtime_error(std::string("Missing value for ") + name);
            }
            return argv[++i];
        };

        if (arg == "--help" || arg == "-h") {
            options.help = true;
        } else if (arg == "--menu") {
            options.menu = true;
        } else if (arg == "--in") {
            options.in_path = need_value("--in");
        } else if (arg == "--out") {
            options.out_path = need_value("--out");
        } else if (arg == "--type") {
            options.type = parse_type(need_value("--type"));
            options.type_set = true;
        } else if (arg == "--seed") {
            options.params.seed = std::stoull(need_value("--seed"));
            options.params.random_seed = false;
        } else if (arg == "--random-seed") {
            options.params.random_seed = true;
        } else if (arg == "--crf") {
            options.params.crf = std::stoi(need_value("--crf"));
        } else if (arg == "--sigma") {
            const double value = std::stod(need_value("--sigma"));
            options.params.blur_sigma = value;
            options.params.gauss_sigma = value;
            options.params.speckle_sigma = value;
        } else if (arg == "--p") {
            options.params.sp_prob = std::stod(need_value("--p"));
        } else if (arg == "--scale") {
            options.params.poisson_scale = std::stod(need_value("--scale"));
        } else if (arg == "--levels") {
            options.params.quant_levels = std::stoi(need_value("--levels"));
        } else if (arg == "--max") {
            options.params.brightness_max = std::stod(need_value("--max"));
        } else if (arg == "--ksize") {
            options.params.motion_ksize = std::stoi(need_value("--ksize"));
        } else if (arg == "--angle") {
            options.params.motion_angle_deg = std::stod(need_value("--angle"));
        } else if (arg == "--amp") {
            const int value = std::stoi(need_value("--amp"));
            options.params.rolling_amp_px = value;
            options.params.shake_amp_px = value;
        } else if (arg == "--freq") {
            options.params.rolling_freq = std::stod(need_value("--freq"));
        } else if (arg == "--k1") {
            options.params.k1 = std::stod(need_value("--k1"));
        } else if (arg == "--k2") {
            options.params.k2 = std::stod(need_value("--k2"));
        } else if (arg == "--strength") {
            options.params.vign_strength = std::stod(need_value("--strength"));
        } else if (arg == "--brightness") {
            options.params.exp_brightness = std::stod(need_value("--brightness"));
        } else if (arg == "--contrast") {
            options.params.exp_contrast = std::stod(need_value("--contrast"));
        } else if (arg == "--dx") {
            options.params.ca_dx = std::stoi(need_value("--dx"));
        } else if (arg == "--dy") {
            options.params.ca_dy = std::stoi(need_value("--dy"));
        } else if (arg == "--crf_low") {
            options.params.crf_low = std::stoi(need_value("--crf_low"));
        } else if (arg == "--bitrate") {
            options.params.bitrate_kbps = std::stoi(need_value("--bitrate"));
        } else {
            throw std::runtime_error("Unknown arg: " + arg);
        }
    }

    options.params.crf = std::clamp(options.params.crf, 0, 51);
    options.params.crf_low = std::clamp(options.params.crf_low, 0, 51);
    options.params.quant_levels = std::clamp(options.params.quant_levels, 2, 256);
    options.params.vign_strength = std::clamp(options.params.vign_strength, 0.0, 1.0);

    return options;
}

// Перемультиплексирует аудио из оригинала в готовый MP4.
void mux_audio_copy_or_aac(
    const std::string& input_path,
    const std::string& video_only_path,
    const std::string& output_path
) {
    const std::string quoted_input = shell_quote(input_path);
    const std::string quoted_video = shell_quote(video_only_path);
    const std::string quoted_output = shell_quote(output_path);

    {
        const std::string command =
            "ffmpeg -hide_banner -loglevel error -y "
            "-i " + quoted_video + " -i " + quoted_input +
            " -map 0:v:0 -map 1:a:0? -c:v copy -c:a copy -shortest -movflags +faststart " + quoted_output;
        if (run_system(command) == 0) {
            return;
        }
    }

    {
        const std::string command =
            "ffmpeg -hide_banner -loglevel error -y "
            "-i " + quoted_video + " -i " + quoted_input +
            " -map 0:v:0 -map 1:a:0? -c:v copy -c:a aac -b:a 192k -shortest -movflags +faststart " + quoted_output;
        if (run_system(command) != 0) {
            throw std::runtime_error("ffmpeg mux failed (copy and AAC fallback both failed)");
        }
    }
}

// Выполняет low bitrate compression напрямую через FFmpeg.
void low_bitrate_compress_direct(
    const std::string& input_path,
    const std::string& output_path,
    const Params& params
) {
    const std::string quoted_input = shell_quote(input_path);
    const std::string quoted_output = shell_quote(output_path);

    const auto build_command = [&](bool use_aac) {
        std::ostringstream command;
        command << "ffmpeg -hide_banner -loglevel error -y -i " << quoted_input << ' ';

        if (params.bitrate_kbps > 0) {
            const int bitrate = std::max(1, params.bitrate_kbps);
            command << "-c:v libx264 -preset veryfast "
                    << "-b:v " << bitrate << "k "
                    << "-maxrate " << bitrate << "k "
                    << "-bufsize " << (2 * bitrate) << "k ";
        } else {
            command << "-c:v libx264 -preset veryfast -crf "
                    << std::clamp(params.crf_low, 0, 51) << ' ';
        }

        if (use_aac) {
            command << "-c:a aac -b:a 192k ";
        } else {
            command << "-c:a copy ";
        }

        command << "-movflags +faststart " << quoted_output;
        return command.str();
    };

    if (run_system(build_command(false)) == 0) {
        return;
    }

    if (run_system(build_command(true)) != 0) {
        throw std::runtime_error("low_bitrate: ffmpeg failed even with AAC fallback");
    }
}

// Открывает MP4-видео для записи, пробуя сначала H.264, затем mp4v.
cv::VideoWriter open_mp4_writer(const std::string& path, double fps, int width, int height) {
    cv::VideoWriter writer(
        path,
        cv::VideoWriter::fourcc('a', 'v', 'c', '1'),
        fps,
        cv::Size(width, height),
        true
    );

    if (!writer.isOpened()) {
        writer.open(
            path,
            cv::VideoWriter::fourcc('m', 'p', '4', 'v'),
            fps,
            cv::Size(width, height),
            true
        );
    }

    if (!writer.isOpened()) {
        throw std::runtime_error(
            "OpenCV: cannot open VideoWriter (mp4). "
            "Try installing ffmpeg-enabled OpenCV or use another MP4 input."
        );
    }

    return writer;
}

// Приводит входной кадр к трехканальному BGR нужного размера.
cv::Mat normalize_bgr_frame(cv::Mat frame, int width, int height) {
    if (frame.channels() == 4) {
        cv::cvtColor(frame, frame, cv::COLOR_BGRA2BGR);
    } else if (frame.channels() == 1) {
        cv::cvtColor(frame, frame, cv::COLOR_GRAY2BGR);
    }

    if (frame.cols != width || frame.rows != height) {
        cv::resize(frame, frame, cv::Size(width, height), 0, 0, cv::INTER_LINEAR);
    }

    return frame;
}

// Применяет gaussian blur напрямую через OpenCV для быстрого пути.
void process_gaussian_blur_frame(cv::Mat& bgr_frame, const Params& params) {
    double sigma = params.blur_sigma;
    if (sigma <= 0.0) {
        sigma = 0.1;
    }

    cv::GaussianBlur(
        bgr_frame,
        bgr_frame,
        cv::Size(0, 0),
        sigma,
        sigma,
        cv::BORDER_DEFAULT
    );
}

// Строит детерминированный seed для покадровой обработки.
uint64_t make_frame_seed(const Params& params, int64_t frame_idx) {
    if (params.random_seed) {
        return static_cast<uint64_t>(std::random_device{}());
    }

    return params.seed ^ (static_cast<uint64_t>(frame_idx) * 0x9E3779B97F4A7C15ULL);
}

// Валидирует обязательные параметры запуска перед обработкой.
void validate_options(Options& options) {
    if (options.in_path.empty() || options.out_path.empty() || !options.type_set) {
        throw std::runtime_error("need --in, --out, --type (or --menu)");
    }

    if (!fs::exists(options.in_path)) {
        throw std::runtime_error("input file not found: " + options.in_path);
    }

    validate_input_path(options.in_path);
    normalize_output_path(options);
}

} // namespace

PerturbType parse_type(const std::string& raw_value) {
    const std::string value = normalize_type_key(raw_value);

    if (value == "1") return PerturbType::GaussianBlur;
    if (value == "2") return PerturbType::SaltPepperNoise;
    if (value == "3") return PerturbType::LowBitrateCompression;
    if (value == "4") return PerturbType::GaussianNoise;
    if (value == "5") return PerturbType::PoissonNoise;
    if (value == "6") return PerturbType::SpeckleNoise;
    if (value == "7") return PerturbType::ColorQuantization;
    if (value == "8") return PerturbType::RandomBrightness;
    if (value == "9") return PerturbType::MotionBlur;
    if (value == "10") return PerturbType::RollingShutter;
    if (value == "11") return PerturbType::CameraShake;
    if (value == "12") return PerturbType::LensDistortion;
    if (value == "13") return PerturbType::Vignetting;
    if (value == "14") return PerturbType::ExposureVariation;
    if (value == "15") return PerturbType::ChromaticAberration;

    if (value == "gaussian_blur" || value == "blur") return PerturbType::GaussianBlur;
    if (value == "salt_and_pepper_noise" || value == "salt_pepper_noise" || value == "salt_pepper" || value == "sp") {
        return PerturbType::SaltPepperNoise;
    }
    if (value == "low_bitrate_compression" || value == "low_bitrate" || value == "compression") {
        return PerturbType::LowBitrateCompression;
    }
    if (value == "gaussian_noise" || value == "gnoise") return PerturbType::GaussianNoise;
    if (value == "poisson_noise" || value == "shot_noise" || value == "poisson") return PerturbType::PoissonNoise;
    if (value == "speckle_noise" || value == "speckle") return PerturbType::SpeckleNoise;
    if (value == "color_quantization" || value == "color_quant" || value == "quant") return PerturbType::ColorQuantization;
    if (value == "random_brightness" || value == "brightness") return PerturbType::RandomBrightness;
    if (value == "motion_blur" || value == "mblur") return PerturbType::MotionBlur;
    if (value == "rolling_shutter" || value == "rolling") return PerturbType::RollingShutter;
    if (value == "camera_shake" || value == "shake") return PerturbType::CameraShake;
    if (value == "lens_distortion" || value == "distortion") return PerturbType::LensDistortion;
    if (value == "vignetting" || value == "vignette") return PerturbType::Vignetting;
    if (value == "exposure_variation" || value == "exposure") return PerturbType::ExposureVariation;
    if (value == "chromatic_aberration" || value == "ca") return PerturbType::ChromaticAberration;

    throw std::runtime_error("Unknown --type: " + raw_value);
}

void process_video(const Options& options) {
    if (options.type == PerturbType::LowBitrateCompression) {
        low_bitrate_compress_direct(options.in_path, options.out_path, options.params);
        return;
    }

    cv::VideoCapture capture(options.in_path);
    if (!capture.isOpened()) {
        throw std::runtime_error("OpenCV: cannot open input video: " + options.in_path);
    }

    const int width = static_cast<int>(capture.get(cv::CAP_PROP_FRAME_WIDTH));
    const int height = static_cast<int>(capture.get(cv::CAP_PROP_FRAME_HEIGHT));
    double fps = capture.get(cv::CAP_PROP_FPS);
    if (!(fps > 0.0)) {
        fps = 30.0;
    }

    const fs::path tmp_path = make_tmp_path(fs::path(options.out_path));
    const std::string tmp_video_only = tmp_path.string();
    cv::VideoWriter writer = open_mp4_writer(tmp_video_only, fps, width, height);

    cv::Mat bgr_frame;
    cv::Mat rgb_frame;
    std::vector<unsigned char> rgb_buffer;
    int64_t frame_idx = 0;

    while (capture.read(bgr_frame) && !bgr_frame.empty()) {
        bgr_frame = normalize_bgr_frame(bgr_frame, width, height);

        if (options.type == PerturbType::GaussianBlur) {
            process_gaussian_blur_frame(bgr_frame, options.params);
            writer.write(bgr_frame);
            ++frame_idx;
            continue;
        }

        cv::cvtColor(bgr_frame, rgb_frame, cv::COLOR_BGR2RGB);
        if (!rgb_frame.isContinuous()) {
            rgb_frame = rgb_frame.clone();
        }

        const size_t nbytes = static_cast<size_t>(width) * height * 3;
        rgb_buffer.assign(rgb_frame.data, rgb_frame.data + nbytes);

        apply_perturbation(
            options.type,
            rgb_buffer.data(),
            width,
            height,
            make_frame_seed(options.params, frame_idx),
            options.params,
            frame_idx
        );

        std::memcpy(rgb_frame.data, rgb_buffer.data(), nbytes);
        cv::cvtColor(rgb_frame, bgr_frame, cv::COLOR_RGB2BGR);
        writer.write(bgr_frame);
        ++frame_idx;
    }

    writer.release();
    capture.release();

    mux_audio_copy_or_aac(options.in_path, tmp_video_only, options.out_path);

    std::error_code error_code;
    fs::remove(tmp_path, error_code);
}

int run(int argc, char** argv) {
#if defined(__unix__) || defined(__APPLE__)
    signal(SIGPIPE, SIG_IGN);
#endif

    try {
        Options options = parse_args(argc, argv);
        if (options.help) {
            print_help();
            return 0;
        }

        if (options.menu || argc == 1) {
            interactive_fill(options);
        }

        try {
            validate_options(options);
        } catch (const std::exception& error) {
            std::cerr << "Error: " << error.what() << "\n";
            std::cerr << "Hint: videonoise --help\n";
            return 2;
        }

        ensure_ffmpeg_available();
        process_video(options);

        std::cout << "OK: " << options.out_path << "\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << "\n";
        return 1;
    }
}

} // namespace videonoise
