# GuitarFX

A minimal real-time guitar effects application for Linux. 

## Tech Stack
* **Language/Standard**: C++23 (compiled with strict warning flags and ASan/UBSan targets)
* **Libraries**: JUCE 8 (Audio Device Management, UI), NeuralAmpModelerCore (AI-powered amp simulation), Eigen (Math kernels), nlohmann_json (Preset serialization)
* **Build System**: CMake + Ninja

---

## Architectural Layout

The application isolates the real-time DSP logic from the desktop application layers to ensure safety, performance, and future expandability (e.g. wrapper into a VST3/LV2 plugin).

```mermaid
graph TD
    A[PipeWire / ALSA] <--> B[AudioEngine]
    B <--> C[DSPEngine]
    C --> D[InputGainProcessor]
    D --> E[NoiseGateProcessor]
    E --> F[NAMProcessor]
    F --> G[CabinetProcessor]
    G --> H[EQProcessor]
    H --> I[OutputProcessor]
    
    J[MainComponent UI] <--> B
    J <--> K[PresetManager]
    L[AsyncAssetLoader] <--> F
    L <--> G
```

1. **`guitarfx-core` (DSP Engine)**: Real-time safe signal processors. Disables denormals using SSE control registers, utilizes linear/exponential parameter smoothing to avoid clicks, and encapsulates the effect chain.
2. **`guitarfx-app` (Desktop App)**: A JUCE 8 standalone client with JACK/ALSA selection, input and output metering, an editable patch grid, NAM and cabinet controls, and patch import/export.
3. **`guitarfx-tests` (Unit Test Suite)**: Automated verification of parameter smoothing, bypass transitions, preset serialization, silence propagation, NaN/Inf robustness, and determinism.
4. **`guitarfx-benchmark` (Headless Benchmark)**: Measures processing duration against low-latency block deadlines to audit real-time CPU consumption.

---

## Real-Time Thread Constraints & Optimizations

The audio callback uses preallocated processing buffers. The desktop publishes routing changes between callbacks and loads audio assets on a worker thread.
* **Background Asset Loading**: Model files (`.nam`) and Cabinet IRs (`.wav`) are read and resampled on a worker thread (`AsyncAssetLoader`). Once loaded, they are swapped into the active processor using atomic pointers.
* **Lock-Free Garbage Collection**: Decommissioned models and IR coefficient vectors are passed to a lock-free Single-Producer Single-Consumer queue (`LockFreePointerQueue`). The loader thread periodically cleans this queue outside of the audio thread.
* **Direct Convolution**: The circular history buffer in `CabinetProcessor` uses a flat layout of size `2 * MAX_IR_SIZE` where the write index wraps at `MAX_IR_SIZE` and writes are duplicated at `+MAX_IR_SIZE`. This gives convolution a contiguous history buffer during playback and crossfades.
* **Brickwall Output Limiter**: A zero-latency safety limiter is integrated into the final output stage to protect hearing and speakers.

---

## Build Instructions

### Prerequisites
Ensure your Linux system has `cmake`, `ninja`, and basic build essentials installed, as well as libraries for ALSA, JACK, and GL.
```bash
sudo apt install build-essential cmake ninja-build libasound2-dev libjack-jackd2-dev libfreetype6-dev libx11-dev libxext-dev libxinerama-dev libxrandr-dev libxcursor-dev libcurl4-openssl-dev
```

### Compile
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -G Ninja
cmake --build build --parallel 8
```

---

## Running the Targets

### 1. Run Unit Tests
```bash
./build/guitarfx-tests
```

### 2. Run Headless Benchmark
```bash
./build/guitarfx-benchmark
```

### 3. Launch Standalone GUI App
```bash
./build/guitarfx-app_artefacts/Release/GuitarFX
```

## Editing a patch

- **Input** and **Output** stay in separate panels when the patch scrolls. Choose the source device and mono channel in **Input**, and the playback device in **Output**. Click either panel’s chevron to collapse or expand it. Choose **Left and right** or **Top and bottom** in **Settings → Workspace appearance → Input / output panels**.
- Zoom around the pointer with the wheel or pinch the trackpad. The toolbar's **−**, **percentage**, and **+** controls zoom out, return to 100%, and zoom in. Keyboard shortcuts are **Ctrl+−**, **Ctrl+0**, and **Ctrl++**.
- Hold the **middle mouse button** and drag to pan. Click the canvas to focus it, then use the **arrow keys** to pan or **Shift+Arrow** to nudge a selected effect.
- Click **Reset** on a processor to restore its default parameters, turn off bypass, and clear its loaded model or IR. A group's **Reset** applies to all its members in one undoable edit.
- Choose a widget from **Add widget** or the canvas context menu, then place it on the grid. Drag a card by its title and resize it from its lower-right corner. Each processor has a minimum size for its full controls. Click the chevron on an effect or group to collapse it to its title. Click again to expand it.
- In **Input → Device**, open **More inputs** for additional ALSA routes and software converters. The selected device always appears in the main list.
- To test the patch, turn on **Sine generator** (**Sine** in the horizontal layout). Pick a note and octave, then click **Play** for a 300 ms note or **Pulse** to repeat it every 600 ms. Change the pitch while pulsing or click **Stop** to silence it. Turn off the generator to return to your selected device and channel.
- Connect an output dot (filled) to an input dot (outlined). Audio follows the connected route from **Input** to **Output**. Right-click a widget for keyboard-accessible connection actions.
- Choose **Add widget → Analysis → Waveform** and connect it between two nodes on the route from **Input** to **Output**. It shows the latest 2,048 samples and passes the signal through unchanged. Place one before an effect and another after it to compare their traces.
- Drag on the background to select effects, then use **Group**. Resizing switches between full controls, a compact list, and a title as space allows. The list follows the group's longest side. Right-click the group header and choose **List direction** to force horizontal or vertical order or return to automatic layout.
- In medium and large groups, drag effects along the group to change their signal order. Pull an effect past the group's edge to detach it.
- **Save** and **Open** include the layout, routing, groups, and processor settings. Use **Undo** and **Redo**, or **Ctrl+Z** and **Ctrl+Y**, for patch edits. **Settings → Workspace appearance** controls snapping, font size and animation speed. Set the speed to zero to disable animations.
- Choose **Light** or **Dark** in **Settings → Workspace appearance**. Each highlight preset adapts to the theme. Expand **Advanced** to pick a custom colour.
- CPU and XRuns appear in Debug builds.

In the **Neural Amp Modeler** card, choose a `.nam` model from the dropdown. The app searches
the Neural Amp Modeler dependency's examples directory by default and loads models when selected.
Use **Folders…** to edit the search directories. Enter one absolute path per line and
click **Save and rescan**. GuitarFX remembers these directories and includes their subfolders.
