# swmcu

**跨平台 MCU 与电子电路模拟器**：在桌面、手机与浏览器中搭建电路、在 3D 工作台上接线和焊接、烧录真实编译的固件，并实时观察 LED、蜂鸣器、串口与波形。

swmcu 使用 **Qt 6 / QML / C++20** 编写，同一套代码可运行于 Windows、macOS、Linux、BSD 家族、Solaris/illumos、Android、iOS/iPadOS、HarmonyOS NEXT、WebAssembly 与嵌入式 Qt 目标平台，并自适应从手机到宽屏桌面的各种尺寸。

> English documentation: [README.md](README.md) · 架构与扩展：[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) · 固件与寄存器：[docs/FIRMWARE.md](docs/FIRMWARE.md) · 打包：[docs/PACKAGING.md](docs/PACKAGING.md) · 国际化：[docs/I18N.md](docs/I18N.md)

![swmcu workbench](docs/screenshots/workbench-dark.png)

## 主要特性

- **3D 虚拟工作台**：带 PCB 纹理的电路板、3D 元件模型、金色排针、程序化导线（`WireGeometry`）、焊点、LED 发光与选中/悬停高亮；支持鼠标、触控板、触摸、手写笔与键盘操作（旋转、平移、缩放、框选拖动、接线、焊接、擦除、按住按钮）。另提供 2D 俯视降级工作台（`-DSWMCU_ENABLE_3D=OFF`）。
- **四块真实 MCU 开发板、三种指令集**：STM32F103 Blue Pill（Cortex-M3）、RP2040 Pico（Cortex-M0+）、GD32VF103 Longan Nano（RISC-V RV32I）、Arduino Uno R3（ATmega328P）。内置实验直接运行真实裸机固件，并非界面动画。
- **固件中心**：支持 Intel HEX、BIN、ELF32、UF2 导入与校验（CRC32、Flash 地址范围、入口地址）、擦除/写入/校验进度、内置实验与已导入固件管理；也支持拖放导入。
- **电路搭建**：4 块开发板与 11 种元件/模块（LED、RGB LED、有源蜂鸣器、按键、电位器、光敏模块、温度模块、电阻、七段数码管、直流电机、舵机），可自由摆放、旋转、复制、删除、接线、焊接，支持撤销/重做。
- **实时仿真**：独立工作线程执行 CPU 指令与寄存器外设；30 Hz 快照刷新串口终端、自动探测的逻辑/模拟波形、引脚电平、CPU 寄存器、时钟/周期/实时倍率/Flash 占用等遥测。
- **32 种语言**：自动识别系统语言并支持运行时切换（含简体中文、繁體中文、日本語、한국어、Deutsch、Français、Español、Русский、Українська 等），32 份 JSON 目录全部钉住键集与占位符。
- **主题与外观**：自动/深色/浅色主题、五种强调色、3D 质量、网格/吸附、Turbo 模式、自动运行、时间戳、减少动画等设置持久化。
- **自适应布局**：宽屏三栏工作台、平板侧滑面板、手机底部导航与紧凑工具栏。
- **跨平台工程化**：CMake 预设、桌面/Android/iOS/HarmonyOS/Web 打包脚本与清单、GitHub Actions、平台与架构矩阵文档（x86_64、Arm64、LoongArch64、RISC-V 64、BSD/Solaris 类系统）。

| 固件中心 | 信号监控 |
| --- | --- |
| ![Firmware hub](docs/screenshots/firmware.png) | ![Signal monitor](docs/screenshots/monitor.png) |

## 快速开始

依赖：Qt **6.8+**（Core、Gui、Qml、Quick、QuickControls2、QuickDialogs2；3D 工作台还需 Quick3D 与 Quick3DHelpers）、CMake 3.21+、Ninja、C++20 编译器。预编译固件已提交，无需交叉编译器即可运行内置实验。

```bash
# 使用预设
QT_ROOT=/path/to/Qt/6.8.3/gcc_64 cmake --preset desktop
cmake --build --preset desktop
ctest --preset desktop
./build/desktop/swmcu            # macOS 可打开 build/desktop/swmcu.app

# 或直接使用 CMake
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=/path/to/Qt/6.8.3/gcc_64
cmake --build build
ctest --test-dir build --output-on-failure
```

无 3D 环境/Web/低端设备可加 `-DSWMCU_ENABLE_3D=OFF` 使用 2D 工作台。详细构建、打包、平台说明见 [docs/BUILDING.md](docs/BUILDING.md)、[docs/PACKAGING.md](docs/PACKAGING.md)、[docs/PLATFORMS.md](docs/PLATFORMS.md)。

## 使用流程

1. 启动后默认加载 **STM32 Blinky Lab**：LED 闪烁、按键接 PA0、蜂鸣器接 PB8、电位器接 ADC1。
2. **工作台**：空白处拖动旋转视角，右键/Shift 拖动平移，滚轮/双指缩放；左侧工具栏切换选择/接线/焊接/擦除；点击元件或导线在右侧检查器编辑；按住按键即可触发输入；拖动元件移动位置（可吸附 0.25 cm 网格）。
3. **接线/焊接**：选择接线工具后依次点击两个引脚；焊接工具点击导线或引脚可添加/移除焊点。
4. **烧录固件**：进入固件中心拖入 `.hex/.bin/.elf/.uf2` 或点击浏览；校验通过后点击「烧录并运行」，会执行擦除、写入、校验并复位。
5. **观察**：进入监控页查看串口、逻辑/模拟波形、引脚电平、轮询遥测与寄存器。
6. **自定义**：设置页可切换主题、强调色、语言、网格/吸附、3D 质量、Turbo、自动运行等；顶部栏月亮/太阳按钮可快速切换明暗。

完整快捷键、元件、固件格式与架构说明见 [README.md](README.md) 与 `docs/`。

## 模拟硬件

| 开发板 | MCU | 内核 | 主频 | Flash | SRAM | 内置实验 |
| --- | --- | --- | --- | --- | --- | --- |
| STM32F103 Blue Pill | STM32F103C8T6 | ARM Cortex-M3 | 72 MHz | 64 KB | 20 KB | STM32 Blinky |
| Arduino Uno R3 | ATmega328P | AVR 8 位 | 16 MHz | 32 KB | 2 KB | Arduino Counter |
| GD32VF103 Longan Nano | GD32VF103C8T6 | RISC-V RV32IM + Zicsr | 108 MHz | 128 KB | 32 KB | GD32 Blinky |
| Raspberry Pi Pico | RP2040 | ARM Cortex-M0+ | 133 MHz | 2 MB | 264 KB | Pico Blinky |

外设覆盖 GPIO、轮询 UART/USART、SysTick/`mcycle` 计时、ADC 与电源轨；电路求解器为行为级（强/中/弱驱动、电阻、按键、二极管、模拟传感器），可检测短路并驱动 LED/蜂鸣器/数码管/电机/舵机，但不是 SPICE 级模拟器。

## 测试与验证

```bash
ctest --test-dir build --output-on-failure
python3 packaging/validate.py
```

测试覆盖：ARM/AVR/RISC-V 指令与标志、四套固件解析（HEX/BIN/ELF/UF2）、四个内置实验在真实 `Machine` 上的端到端运行（启动横幅、LED、按键/蜂鸣器、电位器/ADC、波形、故障）、硬件目录与 32 语言键集/占位符一致性。

本机验证包括：macOS 原生构建与全部测试通过；工作台、固件中心、监控、库、设置、帮助页面及明暗/移动端布局的截图与交互检查；2D 降级构建；打包元数据与脚本检查。在本地补充 Qt 6.8.3 套件后，已实际构建出：**Android 调试 APK**（arm64-v8a + Quick3D，35 MB，`aapt2` 清单与 `apksigner` 验签通过）、**iOS arm64 设备应用**（含 3D，打包为未签名 `.ipa` 与 `.zip`，各 22 MB，需 Apple 签名与描述文件后方可安装到真机）、**iOS 模拟器 x86_64 构建包**，以及可在本机运行的 macOS `.app` 与部署包。**仍需目标环境**：已签名的 Android 发布包/AAB、已签名 IPA、HarmonyOS `.hap`、WebAssembly 包，以及 DMG、MSI、AppImage、DEB/RPM；此外未连接真机/模拟器实机运行移动端应用（无 AVD 系统镜像；Qt 6.8 的 iOS 模拟器库为 x86_64，Apple Silicon 需配合 universal 运行时的 Rosetta 模式）。逐项验证状态见 [docs/PACKAGING.md](docs/PACKAGING.md)。

## 已知限制

- 内核为确定性解释器，非周期精确硅模型；未实现中断/异常向量、RP2040 启动 ROM/双核、RISC-V C/A/F 扩展。
- 外设为行为级轮询模型；未建模时钟树、波特率、DMA、Flash 控制器与低功耗模式。
- 电路求解为行为级，不计算电流、阻抗、线阻与热效应。
- 自定义开发板需在 `src/model/catalog.cpp` 中扩展；目录目前固定 4 块板与 11 种元件。
- 3D 工作台需要 OpenGL ES 3 / Metal / D3D11 / WebGL2 级图形能力；受限平台请使用 2D 降级模式。
- 移动端产物：本机已产出调试 Android APK 与未签名 iOS `.ipa`/`.zip`（位于 `dist/`，不纳入 Git）；应用商店签名包、HarmonyOS `.hap` 与 WebAssembly 需对应 Qt 套件、签名凭据与 CI 环境生成。iOS 模拟器 x86_64 包需 universal 运行时（Rosetta）；尚未在真机/模拟器上实际运行移动端应用。

## 许可与致谢

代码以 [MIT License](LICENSE) 发布。字体 Space Grotesk、JetBrains Mono（SIL OFL 1.1）与 Material Symbols Rounded（Apache-2.0）的许可文本位于 [`resources/fonts/`](resources/fonts)。内置固件为本项目编写的 MIT 许可裸机代码。swmcu 为独立项目，与 STMicroelectronics、Microchip、Arduino、GigaDevice、Raspberry Pi 或 Qt Company 无关联；产品名称仅用于标识兼容硬件。

贡献指南见 [CONTRIBUTING.md](CONTRIBUTING.md)。
