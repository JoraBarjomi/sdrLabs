<a id="readme-top"></a>

<br />
<div align="center">
  <a href="https://github.com/JoraBarjomi/serverVisualProg">
    <img src="Logo.svg" alt="Logo" width="80" height="80">
  </a>

  <h3 align="center">SDR Labs</h3>

  <p align="center">
    C++ приложение для передачи и приёма QPSK-сигналов на ADALM-PlutoSDR с согласованным фильтром, синхронизацией по Баркеру-13 и GUI-анализатором в реальном времени
    <br />
    <a href="https://github.com/JoraBarjomi/sdrLabs"><strong>Explore the docs »</strong></a>
    <br />
    <a href="https://github.com/JoraBarjomi/sdrLabs/issues/new?labels=bug">Report Bug</a>
    &middot;
    <a href="https://github.com/JoraBarjomi/sdrLabs/issues/new?labels=enhancement">Request Feature</a>
  </p>
</div>

<details>
  <summary>Table of Contents</summary>
  <ol>
    <li>
      <a href="#about-the-project">About The Project</a>
      <ul>
        <li><a href="#built-with">Built With</a></li>
      </ul>
    </li>
    <li>
      <a href="#getting-started">Getting Started</a>
      <ul>
        <li><a href="#prerequisites">Prerequisites</a></li>
        <li><a href="#installation">Installation</a></li>
      </ul>
    </li>
    <li><a href="#usage">Usage</a></li>
    <li><a href="#project-structure">Project Structure</a></li>
    <li><a href="#contributing">Contributing</a></li>
    <li><a href="#acknowledgments">Acknowledgments</a></li>
  </ol>
</details>

## About The Project

**SDR Labs** — это многопоточное C++ приложение для работы с трансиверами **ADALM-PlutoSDR** через библиотеку SoapySDR, реализующее полный цикл цифровой передачи и приёма сообщений по радиоканалу:

- **Формирование и передача (TX):** генерация битового пакета с преамбулой Баркера-13, QPSK-модуляция, upsampling (`sps = 10`) и прямоугольный формирующий фильтр (`convolve`)
- **Приём и DSP-обработка (RX):** согласованный фильтр, удаление постоянной составляющей (DC), кадровая синхронизация на базе дифференциальной корреляции Баркера-13, оценка и компенсация сдвига несущей частоты (CFO) и удержание фазы петлёй DD-PLL
- **GUI-анализатор в реальном времени:** отображение спектра (`FFT`), водопада (`Waterfall`), созвездия `I/Q`, осциллографа, глазковых диаграмм, авто- и кросс-корреляции на базе **Dear ImGui** и **ImPlot**
- **Интерактивное управление SDR:** перестройка несущих частот и усиления (`RX Gain` / `TX Gain`) на лету без перезапуска стримов, запись сырых `.pcm` дампов и экспорт буфера в CSV

### Built With

[![C++][Cpp-shield]][Cpp-url] [![CMake][CMake-shield]][CMake-url] [![SoapySDR][Soapy-shield]][Soapy-url] [![PlutoSDR][Pluto-shield]][Pluto-url] [![Dear ImGui][ImGui-shield]][ImGui-url] [![ImPlot][ImPlot-shield]][ImPlot-url]

## Getting Started

Чтобы собрать и запустить проект локально, выполните следующие шаги.

### Prerequisites

Установите системные зависимости и драйверы для PlutoSDR.

- **Debian / Ubuntu**

  ```sh
  sudo apt update
  sudo apt install -y \
      cmake build-essential \
      libsoapysdr-dev soapysdr-tools \
      libiio-dev libad9361-dev \
      libsdl2-dev libglew-dev
  ```

- **Arch Linux**
  ```sh
  sudo pacman -S cmake soapysdr libiio libad9361 sdl2 glew
  ```

> **Примечание:** убедитесь, что установлен модуль `SoapyPlutoSDR` и система видит подключённый трансивер через `SoapySDRUtil --find`.

### Installation

1. Клонируйте репозиторий
   ```sh
   git clone --recurse-submodules https://github.com/JoraBarjomi/sdrLabs.git
   ```
2. Перейдите в директорию проекта
   ```sh
   cd sdrLabs
   ```
3. Создайте и перейдите в директорию сборки
   ```sh
   mkdir build && cd build
   ```
4. Соберите проект
   ```sh
   cmake ..
   make -j$(nproc)
   ```

## Usage

1. Найдите USB URI подключённых устройств ADALM-PlutoSDR:

   ```sh
   SoapySDRUtil --find
   ```

2. Запустите программу из директории `build/` в нужном режиме (`rx`, `tx` или `both`):
   - **Приёмник с GUI-анализатором и декодером:**
     ```sh
     ./sdr rx usb:1.5.5
     ```
   - **Передатчик (по умолчанию запускается без дублирующего окна GUI):**
     ```sh
     ./sdr tx usb:1.6.5
     ```
   - **Одновременная работа с двумя PlutoSDR в одном процессе:**
     ```sh
     ./sdr both usb:1.6.5 usb:1.5.5
     ```

   Дополнительные флаги запуска: `--gui` (принудительно открыть окно), `--no-gui` (консольный режим).

3. В интерфейсе GUI:
   - Перейдите на вкладку **SDR / DSP** и выставьте `RX Gain` (`30–50 дБ`) и `TX Gain` (`50–70 дБ`).
   - При обнаружении преамбулы Баркера-13 в терминале и во вкладке **Лог** появятся декодированные сообщения:
     ```text
     SYNC [idx=722, corr=1.00, CFO=328 Hz]: "Hello, world!"
     ```

## Project Structure

```text
sdrLabs/
├── main.cpp              # Инициализация SoapySDR, потоки TX/RX, вызов DSP-конвейера
├── utils/
│   ├── bitsGen.h/.cpp    # Формирование битов кадра (Баркер-13 + полезная нагрузка)
│   ├── mapper.h/.cpp     # QPSK-модулятор и upsampling
│   ├── convoltion.h/.cpp # Свёртка (формирующий и согласованный фильтры)
│   └── sync.h            # Поиск Баркера-13, компенсация CFO, DD-PLL и QPSK-декодер
└── gui/
    ├── shared.h          # Потокобезопасный обмен данными (mutex / std::atomic)
    ├── gui.h             # Заголовок GUI-модуля
    └── gui.cpp           # Интерфейс анализатора на SDL2 + ImGui + ImPlot
```

## Contributing

<a href="https://github.com/JoraBarjomi/sdrLabs/graphs/contributors">
  <img src="https://contrib.rocks/image?repo=JoraBarjomi/sdrLabs" alt="contrib.rocks image" />
</a>

[Cpp-shield]: https://img.shields.io/badge/C%2B%2B-17-00599C?style=for-the-badge&logo=c%2B%2B&logoColor=white
[Cpp-url]: https://isocpp.org/
[CMake-shield]: https://img.shields.io/badge/CMake-064F8C?style=for-the-badge&logo=cmake&logoColor=white
[CMake-url]: https://cmake.org/
[Soapy-shield]: https://img.shields.io/badge/SoapySDR-2E7D32?style=for-the-badge&logo=radio&logoColor=white
[Soapy-url]: https://github.com/pothosware/SoapySDR
[Pluto-shield]: https://img.shields.io/badge/ADALM--PlutoSDR-0067B8?style=for-the-badge&logo=analogdevices&logoColor=white
[Pluto-url]: https://wiki.analog.com/university/tools/pluto
[ImGui-shield]: https://img.shields.io/badge/Dear%20ImGui-0A0A0A?style=for-the-badge&logo=cplusplus&logoColor=white
[ImGui-url]: https://github.com/ocornut/imgui
[ImPlot-shield]: https://img.shields.io/badge/ImPlot-114CB3?style=for-the-badge&logo=cplusplus&logoColor=white
[ImPlot-url]: https://github.com/epezent/implot
