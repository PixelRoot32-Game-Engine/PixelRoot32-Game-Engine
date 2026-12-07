/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */
#pragma once
#include "core/SceneManager.h"
#include "graphics/TransitionEffect.h"
#include <optional>
#include "graphics/Renderer.h"
#include "input/InputConfig.h"
#include "input/InputManager.h"
#include "graphics/DisplayConfig.h"
#include "audio/AudioConfig.h"
#include "audio/AudioEngine.h"
#include "audio/MusicPlayer.h"
#include "platforms/PlatformCapabilities.h"

#if PIXELROOT32_ENABLE_GAMEPLAY_EVENTS
#include "gameplay/GameplayEventBus.h"
#endif

#if PIXELROOT32_ENABLE_TOUCH
#include "input/TouchEventDispatcher.h"
#include "input/TouchEvent.h"
#include "input/TouchPoint.h"

// Forward declaration
namespace pixelroot32 { namespace input { class TouchManager; } }
#endif

#if PIXELROOT32_ENABLE_NETWORKING
// Forward declaration only: Engine borrows the session and never needs its
// definition in this header, keeping the networking arrays out of every game
// that merely includes Engine.h.
namespace pixelroot32 { namespace networking { class NetSession; } }
#endif

namespace pixelroot32::core {

/**
 * @class Engine
 * @brief The main engine class that manages the game loop and core subsystems.
 *
 * Engine acts as the central hub of the game engine. It initializes and manages
 * the Renderer, InputManager, AudioEngine, SceneManager, and optionally Touch system.
 * It runs the main game loop, handling timing (delta time), updating the current 
 * scene, and rendering frames.
 *
 * ## Touch Pipeline (PIXELROOT32_ENABLE_TOUCH)
 *
 * When touch is enabled (default), Engine automatically:
 *   1. Processes mouse events (Native) or receives injected touch points (ESP32)
 *   2. Applies gesture detection (Click, DoubleClick, LongPress, Drag)
 *   3. Sends events to the current scene via Scene::processTouchEvents()
 *
 * The order inside Scene::processTouchEvents is guaranteed:
 *   UIManager::processEvents (marks consumed) → onUnconsumedTouchEvent (virtual).
 *
 * Set PIXELROOT32_ENABLE_TOUCH=0 in platform defines to disable (saves ~200 bytes).
 *
 * ## Networking Pipeline (PIXELROOT32_ENABLE_NETWORKING)
 *
 * The application owns the transport and the NetSession and registers the
 * session with setNetworkSession(); Engine only borrows it. Each update()
 * pumps the session once and dispatches its queued events to the scene that is
 * current at drain time, before Scene::update():
 *
 *   input -> session update + dispatch -> scene update -> touch dispatch.
 */
class Engine {
public:
    /**
     * @brief Constructs the Engine with custom display, input and audio configurations.
     * @param displayConfig Configuration settings for the display (width, height, rotation, etc.).
     * @param inputConfig Configuration settings for the input system (pins, buttons).
     * @param audioConfig Configuration settings for the audio system.
     */
    Engine(pixelroot32::graphics::DisplayConfig&& displayConfig, const pixelroot32::input::InputConfig& inputConfig, const pixelroot32::audio::AudioConfig& audioConfig);
    Engine(pixelroot32::graphics::DisplayConfig&& displayConfig, const pixelroot32::input::InputConfig& inputConfig);
    Engine(pixelroot32::graphics::DisplayConfig&& displayConfig);

    Engine(const pixelroot32::graphics::DisplayConfig& displayConfig, const pixelroot32::input::InputConfig& inputConfig, const pixelroot32::audio::AudioConfig& audioConfig);

    /**
     * @brief Constructs the Engine with custom display and input configurations.
     * @param displayConfig Configuration settings for the display (width, height, rotation, etc.).
     * @param inputConfig Configuration settings for the input system (pins, buttons).
     */
    Engine(const pixelroot32::graphics::DisplayConfig& displayConfig, const pixelroot32::input::InputConfig& inputConfig);

    /**
     * @brief Constructs the Engine with custom display configuration and default input settings.
     * @param displayConfig Configuration settings for the display.
     */
    Engine(const pixelroot32::graphics::DisplayConfig& displayConfig);

    /**
     * @brief Destructor. Cleans up engine resources.
     */
    ~Engine();

    /**
     * @brief Initializes the engine subsystems.
     * 
     * This method must be called before run(). It initializes the Renderer,
     * InputManager, and sets up the initial state.
     */
    void init();

    /**
     * @brief Starts the main game loop.
     *
     * Infinite loop: update() each iteration; draw() and present() only when the active
     * scene's Scene::shouldRedrawFramebuffer() is true (always when PIXELROOT32_ENABLE_DEBUG_OVERLAY).
     */
    void run();

    /**
     * @brief Gets the time elapsed since the last frame.
     * @return The delta time in milliseconds.
     */
    unsigned long getDeltaTime() const { return deltaTime; }

    /**
     * @brief Gets the number of milliseconds since the engine started.
     * @return The time in milliseconds.
     */
    unsigned long getMillis() const;
    
    /**
     * @brief Sets the current active scene.
     * @param newScene Pointer to the new Scene to become active.
     */
    void setScene(Scene* newScene);

    /**
     * @brief Start a visual scene transition (Fade, Iris, or DiagonalWipe).
     * @param newScene The target scene to transition to.
     * @param type TransitionType::Fade, TransitionType::Iris, or TransitionType::DiagonalWipe.
     * @param durationMs Duration of each phase (Out and In) in ms.
     *
     * Delegates to SceneManager::transitionToScene(). Ignored if a
     * transition is already in progress.
     */
    void triggerTransition(Scene* newScene,
                           pixelroot32::graphics::TransitionType type,
                           unsigned long durationMs);

    /**
     * @brief Start a visual scene transition with direction-specific iris centers.
     * @param newScene The target scene to transition to.
     * @param type TransitionType::Fade, TransitionType::Iris, or TransitionType::DiagonalWipe.
     * @param durationMs Duration of each phase (Out and In) in ms.
     * @param irisOutCx Iris center X for Out (closing) phase.
     * @param irisOutCy Iris center Y for Out (closing) phase.
     * @param irisInCx Iris center X for In (opening) phase.
     * @param irisInCy Iris center Y for In (opening) phase.
     *
     * Delegates to SceneManager::transitionToScene() with centers.
     * Only meaningful for Iris transitions — Fade ignores centers.
     */
    void triggerTransition(Scene* newScene,
                           pixelroot32::graphics::TransitionType type,
                           unsigned long durationMs,
                           int irisOutCx, int irisOutCy,
                           int irisInCx, int irisInCy);

    /**
     * @brief Start a visual scene transition from the full per-call description.
     * @param newScene The target scene to transition to.
     * @param config Transition type, duration, wipe direction, iris centers
     *        and DiagonalWipe sub-step (issue #240).
     *
     * The existing overloads stay and forward to it with defaults.
     * Delegates to SceneManager::transitionToScene(). Ignored if a
     * transition is already in progress.
     */
    void triggerTransition(Scene* newScene,
                           const pixelroot32::graphics::TransitionConfig& config);

    /**
     * @brief Retrieves the currently active scene.
     * @return Optional pointer to the current Scene, or nullopt if none is set.
     */
    std::optional<Scene*> getCurrentScene() const { return sceneManager.getCurrentScene(); }
    
    /**
     * @brief Replaces the current renderer instance.
     * @param newRenderer R-value reference to the new Renderer to use.
     */
    void setRenderer(pixelroot32::graphics::Renderer&& newRenderer) { renderer = std::move(newRenderer); }

    /**
     * @brief Provides access to the Renderer subsystem.
     * @return Reference to the current Renderer.
     */
    pixelroot32::graphics::Renderer& getRenderer();

    /**
     * @brief Provides access to the InputManager subsystem.
     * @return Reference to the InputManager    .
     */
    pixelroot32::input::InputManager& getInputManager() { return inputManager; }
    
    #if PIXELROOT32_ENABLE_TOUCH
    /**
     * @brief Provides access to the touch event system.
     * @return Reference to the TouchEventDispatcher.
     * 
     * Use this to inject touch points on ESP32 (via TouchManager):
     *   engine.getTouchDispatcher().processTouch(id, pressed, x, y, timestamp);
     */
    pixelroot32::input::TouchEventDispatcher& getTouchDispatcher() { return touchDispatcher; }
    
    /**
     * @brief Check if there are pending touch events.
     * @return true if there are events in the queue.
     */
    bool hasTouchEvents() const { return touchDispatcher.hasEvents(); }
    
    /**
     * @brief Set the TouchManager for automatic touch processing.
     * @param touchManager Pointer to the TouchManager instance.
     * 
     * On ESP32, call this once in setup() after touchManager.init():
     *   touchManager.init();
     *   engine.setTouchManager(&touchManager);
     * 
     * Then in loop(), just call engine.run() - Engine handles:
     *   - Polling touchManager.getTouchPoints() each frame
     *   - Detecting touch release (when count goes from >0 to 0)
     *   - Sending gesture events to the current scene
     * 
     * This eliminates the need to manually inject touch points or track release state.
     */
    void setTouchManager(pixelroot32::input::TouchManager* touchManager);
    #endif
    
    #ifdef PLATFORM_NATIVE
    /**
     * @brief Connect InputManager to Drawer for mouse-to-touch mapping.
     * @param inputManager Pointer to the InputManager.
     * 
     * Called automatically in init() for Native builds.
     */
    void connectInputToDrawer();
    #endif

#if PIXELROOT32_ENABLE_UI_SYSTEM
    /**
     * @brief Provides access to the UI system via the current scene.
     * 
     * This is a hybrid approach - UI is scene-managed but accessible through Engine.
     * The UIManager is owned by each Scene, so this delegates to the current scene's
     * UIManager. This allows code that has an Engine reference to also access UI
     * functionality without needing direct scene access.
     * 
     * @return Reference to the current scene's UIManager.
     * @note Asserts if no scene is currently active.
     */
    graphics::ui::UIManager& getUIManager();
#endif

#if PIXELROOT32_ENABLE_AUDIO
    /**
     * @brief Provides access to the AudioEngine subsystem.
     * @return Reference to the AudioEngine.
     */
    pixelroot32::audio::AudioEngine& getAudioEngine() { return audioEngine; }

    /**
     * @brief Provides access to the MusicPlayer subsystem.
     * @return Reference to the MusicPlayer.
     */
    pixelroot32::audio::MusicPlayer& getMusicPlayer() { return musicPlayer; }
#endif

    using PlatformCapabilities = pixelroot32::platforms::PlatformCapabilities;

    /**
     * @brief Gets the capabilities of the current hardware platform.
     * @return Reference to the PlatformCapabilities.
     */
    const PlatformCapabilities& getPlatformCapabilities() const { return capabilities; }

#if PIXELROOT32_ENABLE_GAMEPLAY_EVENTS
    /**
     * @brief Provides access to the Engine-owned GameplayEventBus.
     * @return Reference to the GameplayEventBus.
     *
     * The bus is a single Engine-owned instance, wired into SceneManager by
     * Engine::init() (mirrors setTransitionEffect()). It is drained on every
     * scene swap; see gameplay::GameplayEventBus for the full contract.
     */
    pixelroot32::gameplay::GameplayEventBus& getGameplayEventBus() { return gameplayEventBus_; }
#endif

#if PIXELROOT32_ENABLE_NETWORKING
    /**
     * @brief Registers the networking session Engine pumps and dispatches from.
     * @param session Session to borrow, or nullptr to disable networking.
     *
     * Ownership stays with the application, exactly like setTouchManager():
     * Engine does not initialize, configure or shut the session down, and it
     * never keeps more than the raw pointer. The session must outlive its
     * registration.
     *
     * While a session is registered, every update() calls session->update()
     * once with the frame timestamp and then drains its event queue, invoking
     * Scene::onNetworkEvent() for each event on the scene that is current at
     * drain time. Dispatch happens before Scene::update() so the scene can
     * react in the same frame. With nullptr, update() skips networking
     * entirely and no hook is called.
     */
    void setNetworkSession(pixelroot32::networking::NetSession* session) {
        networkSession = session;
    }

    /**
     * @brief Returns the session currently registered with the Engine.
     * @return Borrowed session pointer; nullptr when none is registered.
     */
    pixelroot32::networking::NetSession* getNetworkSession() {
        return networkSession;
    }
#endif

protected:
    SceneManager sceneManager; ///< Manages scene transitions and the scene stack.
    pixelroot32::graphics::Renderer renderer;         ///< Handles all graphics rendering operations.
    pixelroot32::input::InputManager inputManager; ///< Manages user input.
    PlatformCapabilities capabilities;             ///< Hardware capabilities of the current platform.
    
    // Touch subsystem
    #if PIXELROOT32_ENABLE_TOUCH
        pixelroot32::input::TouchEventDispatcher touchDispatcher;  ///< Touch event state machine and queue.
        pixelroot32::input::TouchManager* touchManager;  ///< External TouchManager for ESP32 (optional).
        bool wasTouchActive;  ///< Track previous frame's touch state for release detection.
        int16_t lastTouchX;  ///< Last touch X for release event.
        int16_t lastTouchY;  ///< Last touch Y for release event.
    #endif
    
    // Audio subsystems
    #if PIXELROOT32_ENABLE_AUDIO
        pixelroot32::audio::AudioEngine audioEngine;   ///< Manages audio playback.
        pixelroot32::audio::MusicPlayer musicPlayer;   ///< Manages music sequencing.
    #endif

    // Transition effect subsystem (always declared; stub when feature disabled)
    pixelroot32::graphics::TransitionEffect transitionEffect_; ///< Scene transition effect (Fade/Iris).

#if PIXELROOT32_ENABLE_GAMEPLAY_EVENTS
    pixelroot32::gameplay::GameplayEventBus gameplayEventBus_; ///< Engine-owned single instance, wired to SceneManager in init().
#endif

#if PIXELROOT32_ENABLE_NETWORKING
    pixelroot32::networking::NetSession* networkSession = nullptr; ///< Borrowed session; Engine never owns, initializes or shuts it down.
#endif

    unsigned long previousMillis; ///< Timestamp of the previous frame.
    unsigned long deltaTime;      ///< Calculated time difference between frames.

    /**
     * @brief Scene generation the last drawn frame belonged to.
     *
     * `SceneManager` bumps its generation whenever the scene stack changes (a
     * scene switch, push or pop). When this differs at the top of draw(), the
     * frame is not a continuation of the previous one, so a selective clear
     * would leave the previous scene's pixels outside the new scene's dirty
     * marks and a warm `StaticLayerSnapshot` restore would repaint only those
     * cells. Forcing a full redraw makes beginFrame() take its full-clear path,
     * which makes the snapshot copy the whole buffer and the present send the
     * whole frame. Steady frames keep the generation, and their bands.
     */
    uint32_t lastDrawnSceneGeneration_ = 0;

    /**
     * @brief Updates the game logic.
     * 
     * Called once per frame. Updates the input manager and the current scene.
     */
    void update();

    /**
     * @brief Renders the current frame.
     * 
     * Called once per frame. Clears the buffer, asks the scene to draw itself, and sends the buffer to the display.
     */
    void draw();

    /**
     * @brief Draws a debug overlay with real-time engine metrics.
     * Shows FPS, CPU usage (estimated), and RAM usage.
     */
    void drawDebugOverlay(pixelroot32::graphics::Renderer& r);

    static constexpr int DEBUG_UPDATE_INTERVAL = 16;  ///< Update metrics every N frames.
    int debugUpdateCounter = 0;                         ///< Frame counter for updates.
    unsigned long debugAccumulatedMs = 0;               ///< Accumulated time for FPS calculation.
    
    // Cached strings for rendering to minimize per-frame overhead
    char fpsStr[12] = "FPS: 0";
    char ramStr[16] = "RAM: 0K";
    char cpuStr[12] = "CPU: 0%";
};

}
