# Video Perturbations

Утилита на C++ для имитации 15 типов шумовых и артефактных воздействий на видео.
Проект работает только с файлами `mp4`: входной файл должен быть `mp4`, результат тоже сохраняется в `mp4`.
Аудиодорожка не искажается и переносится из исходного файла в итоговый файл.

## Зависимости
- CMake
- FFmpeg (`ffmpeg`, `ffprobe`)
- OpenCV 4
- (опционально) `git-lfs` для скачивания `ArEnAV_preview`

## Установка
```bash
brew install cmake ffmpeg opencv pkg-config git-lfs
git lfs install
cmake -S . -B build -DOpenCV_DIR="$(brew --prefix opencv)/lib/cmake/opencv4"
cmake --build build -j
```

## Основные команды
```bash
./build/videonoise --help
./build/videonoise -h
./build/videonoise --menu
./build/videonoise --in input.mp4 --out output.mp4 --type gaussian_blur --sigma 2.0
```

## Все поддерживаемые аргументы
- `--help`, `-h` — показать справку
- `--menu` — запустить интерактивный режим
- `--in <input.mp4>` — путь к входному MP4
- `--out <output.mp4>` — путь к выходному MP4
- `--type <name|1..15>` — выбрать тип искажения по имени или номеру
- `--seed <uint64>` — фиксированный seed
- `--random-seed` — случайный seed на каждый запуск
- `--crf <0..51>` — CRF для кодирования `low_bitrate`
- `--sigma <float>` — sigma для `gaussian_blur`, `gaussian_noise`, `speckle_noise`
- `--p <float>` — вероятность для `salt_pepper_noise`
- `--scale <float>` — интенсивность для `poisson_noise`
- `--levels <int>` — число уровней для `color_quantization`
- `--max <float>` — амплитуда для `random_brightness`
- `--ksize <int>` — размер ядра для `motion_blur`
- `--angle <float>` — угол размытия для `motion_blur`
- `--amp <int>` — амплитуда для `rolling_shutter` или `camera_shake`
- `--freq <float>` — частота для `rolling_shutter`
- `--k1 <float>` — первый коэффициент для `lens_distortion`
- `--k2 <float>` — второй коэффициент для `lens_distortion`
- `--strength <float>` — сила затемнения для `vignetting`
- `--brightness <float>` — яркость для `exposure_variation`
- `--contrast <float>` — контраст для `exposure_variation`
- `--dx <int>` — сдвиг по X для `chromatic_aberration`
- `--dy <int>` — сдвиг по Y для `chromatic_aberration`
- `--bitrate <int>` — битрейт в kbps для `low_bitrate`
- `--crf_low <int>` — CRF для `low_bitrate`, если `--bitrate 0`

## Поддерживаемые значения `--type`
- `1`, `gaussian_blur`, `blur`
- `2`, `salt_and_pepper_noise`, `salt_pepper_noise`, `salt_pepper`, `sp`
- `3`, `low_bitrate_compression`, `low_bitrate`, `compression`
- `4`, `gaussian_noise`, `gnoise`
- `5`, `poisson_noise`, `shot_noise`, `poisson`
- `6`, `speckle_noise`, `speckle`
- `7`, `color_quantization`, `color_quant`, `quant`
- `8`, `random_brightness`, `brightness`
- `9`, `motion_blur`, `mblur`
- `10`, `rolling_shutter`, `rolling`
- `11`, `camera_shake`, `shake`
- `12`, `lens_distortion`, `distortion`
- `13`, `vignetting`, `vignette`
- `14`, `exposure_variation`, `exposure`
- `15`, `chromatic_aberration`, `ca`

## Примеры для всех 15 искажений
```bash
./build/videonoise --in input.mp4 --out out_blur.mp4 --type gaussian_blur --sigma 2.0
./build/videonoise --in input.mp4 --out out_sp.mp4 --type salt_pepper_noise --p 0.02
./build/videonoise --in input.mp4 --out out_lowbitrate.mp4 --type low_bitrate --bitrate 350
./build/videonoise --in input.mp4 --out out_gnoise.mp4 --type gaussian_noise --sigma 10.0
./build/videonoise --in input.mp4 --out out_poisson.mp4 --type poisson_noise --scale 1.0
./build/videonoise --in input.mp4 --out out_speckle.mp4 --type speckle_noise --sigma 0.10
./build/videonoise --in input.mp4 --out out_quant.mp4 --type color_quantization --levels 16
./build/videonoise --in input.mp4 --out out_brightness.mp4 --type random_brightness --max 0.15
./build/videonoise --in input.mp4 --out out_motion.mp4 --type motion_blur --ksize 9 --angle 20
./build/videonoise --in input.mp4 --out out_rolling.mp4 --type rolling_shutter --amp 8 --freq 0.02
./build/videonoise --in input.mp4 --out out_shake.mp4 --type camera_shake --amp 8
./build/videonoise --in input.mp4 --out out_distortion.mp4 --type lens_distortion --k1 -0.2 --k2 0.0
./build/videonoise --in input.mp4 --out out_vignette.mp4 --type vignetting --strength 0.5
./build/videonoise --in input.mp4 --out out_exposure.mp4 --type exposure_variation --brightness 0.12 --contrast 0.15
./build/videonoise --in input.mp4 --out out_ca.mp4 --type chromatic_aberration --dx 3 --dy 0
```

## Интерактивный режим
```bash
./build/videonoise --menu
```
