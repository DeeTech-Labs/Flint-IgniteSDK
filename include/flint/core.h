#pragma once
#include "diagnostics.h"
#include "icons.h"
#include "protocol.h"
#include "runtime.h"
#include <optional>
namespace flint {
inline constexpr uint64_t CapDeclarative = 1, CapResources = 2, CapPackages = 4, CapMetrics = 8,
                          CapUsb = 16, CapBle = 32;
#ifdef FLINT_ENABLE_LUA
inline constexpr uint64_t HostLogicCapabilities = CapLua | CapAppApi | CapTouchEvents |
    CapInteractiveUi | CapTouchBounds | CapPreferenceEvents | CapUtf8Cursor | sensors::Capability;
#else
inline constexpr uint64_t HostLogicCapabilities = 0;
#endif
enum class BleLinkState { unavailable, off, starting, advertising, connected, stopping, error };
struct Platform {
    BackgroundPolicy background;
    std::function<MemoryBudget()> background_available_memory;
    std::function<bool()> background_low_energy;
    std::string build_id;
    // Stable package admissibility limit, independent of temporary heap pressure.
    MemoryBudget memory{48 * 1024, 0, 4096};
    std::function<MemoryBudget()> available_memory;
    uint64_t capabilities{CapDeclarative | CapResources | CapPackages | CapMetrics |
        HostLogicCapabilities | CapCompanionDemand | CapSessionClose};
    std::function<uint64_t()> monotonic;
    // Non-owning, outlives Core. Methods only exchange bounded state, never wait for hardware.
    sensors::Backend *sensors{};
    std::function<Error(uint64_t &)> rtc_read;
    std::function<Error(uint64_t, uint64_t &)> rtc_set;
    std::function<Error(uint64_t, bool &)> rtc_result;
    std::function<Error(unsigned, unsigned)> beep;
    std::function<Error(bool)> mute_apply;
    std::function<Error(unsigned)> brightness_apply;
    std::function<uint64_t()> free_storage;
    std::function<Values()> diagnostics;
    std::function<Bytes(std::string_view)> pairing;
    // Read-only power fields supplied by the device adapter; absent means unsupported.
    std::function<Error(std::string_view, AppReply &)> power;
    // Optional profiling clock in microseconds; independent of scheduling in milliseconds.
    std::function<uint64_t()> microseconds;
    // Check is read-only; apply queues a hardware intent after durable settings commit.
    std::function<Error(bool)> ble_check;
    std::function<void(bool)> ble_apply;
    bool rename_open_files{true};
    bool require_factory{};
    // Device adapter sets this only for a physical power-on reset, never wake/restart.
    bool power_on{};
    // Device-owned package status presentation; the foreground application keeps running.
    bool system_ui{};
    // Optional owner-thread paint sink before a synchronous storage mutation.
    // May paint the supplied scene; must not mutate/reenter lifecycle or package operations.
    std::function<void(const FlintRender::Scene &)> present;
    struct PairingPrompt {
        int32_t code{-1};
        std::array<uint8_t, 6> address{};
        uint8_t address_type{};
    };
    std::function<PairingPrompt()> pairing_prompt;
    // Opt in only if factory is immutable and user catalog changes go through PackageManager.
    bool read_only_factory{};
    // Opt in only if publishing valid rtc_read data wakes the owner to call tick().
    // Otherwise armed alarms retry an unavailable boot clock once per second.
    bool rtc_wakes_core{};
    // Optional cached GAP snapshot. Never wait for hardware or identify a Companion client.
    std::function<BleLinkState()> ble_link_state;
    // Local boot policy for this Core lifetime only. Never persisted by the SDK.
    bool safe_mode{};
};
struct Session {
    bool authenticated{}, compatible{};
    uint64_t id{};
};
struct PermissionRecord {
    std::string package, permission, scope;
    uint64_t generation{}, expires{}, session{}, action{};
    bool enabled{};
};
enum class DisplayState { active, off };
struct ClockChooserState {
    std::string target, name, error;
    size_t index{}, count{};
    bool selected{}, done{}, preview{};
};
class Core {
    struct BackgroundState;
    struct HostBinding {
        Core *core{};
        InstanceKey key{};
        size_t slot{};
        bool service{}, closing{}, preview{};
    };
    struct Caller {
        const Manifest *manifest{};
        const ComponentInfo *component{};
        Principal principal{};
        InstanceKey key{};
        bool active{}, service{}, system{};
    };
    Platform platform_;
    PackageManager packages_;
    sensors::Broker sensors_;
    Runtime runtime_;
    HostBinding foregroundBinding_;
    std::unique_ptr<BackgroundState> background_;
    AppHost instanceHost(HostBinding &);
    void cancelInstance(HostBinding &);
    Caller caller(HostBinding &);
    HostBinding *binding(InstanceKey);
    Error authorize(
        HostBinding &, std::string_view, std::string_view scope = {}, uint64_t session = 0);
    Error authorizeCaller(
        const Caller &, std::string_view, std::string_view scope = {}, uint64_t session = 0);
    Error ipcCall(HostBinding &, const IpcRequest &, IpcReply &);
    bool ipcEvent(HostBinding &, IpcEvent &);
    Error handleBackground(Method, Reader &, Writer &, const Session &);
    bool backgroundTick(uint64_t);
    void faultService(std::string_view, Error);
    uint64_t backgroundNextWake() const;
    bool foregroundEventsPending() const;
    void stopPackageServices(std::string_view, ServiceReason);
    void forgetPackageServices(std::string_view id);
    static void clearPackageAutostart(Values &settings, std::string_view id);
    void reconcileServices();
    void backgroundBegin();
    bool autostartConfigured() const;
    Error serviceControl(HostBinding &, const ServiceRequest &, ServiceInfo &);
    void describeService(const Installed &, const ComponentInfo &, ServiceInfo &);
    Error serviceRow(uint16_t, ServiceInfo &);
    void loadSharedState(std::string_view);
    Error authorizeApp(std::string_view name, std::string_view scope = {}, uint64_t session = 0);
    Error sensorCall(HostBinding &, const sensors::Request &, sensors::Reply &);
    bool sensorEvent(HostBinding &, sensors::Event &);
    void sensorOwner();
    struct SensorDiagnostic {
        uint64_t session{}, expires{}, next{}, lastSample{}, lastGeneration{};
        sensors::SourceId source{};
        sensors::Mask channels{};
        uint32_t interval{};
    } sensorDiagnostic_;
    void stopSensorDiagnostic();
    Error handleSensor(Method, Reader &, Writer &, const Session &);
    uint64_t rtcToken_{}, rtcDeadline_{}, rtcNext_{UINT64_MAX};
    Error rtcError_{Error::ok};
    uint8_t rtcState_{};
    bool rtcBootAccepted_{};
    enum class TimeOrigin : uint8_t { companion, manual };
    std::optional<TimeOrigin> timeOrigin_;
    Error setUtc(uint64_t epoch, TimeOrigin origin);
    void systemTick(uint64_t at);
    void brightnessTick(uint64_t at);
    Error systemSetting(std::string_view key, std::string_view value, bool manual = false);
    bool autoBrightnessAvailable() const;
    sensors::SourceId lightSource_{};
    double filteredLux_{};
    static constexpr uint32_t LightPeriodMs = 1000;
    uint64_t lightSample_{}, lightGeneration_{}, lightWakeAt_{};
    // A stale sample stays excluded after the wake grace period expires.
    bool luxValid_{}, displayOff_{}, awaitingLight_{}, lightGrace_{};
    enum class LightState : uint8_t { idle, active, restoring, waiting };
    LightState lightState_{};
    unsigned brightness_{101}, policyBrightness_{101}, brightnessOverride_{};
    uint64_t brightnessAt_{}, brightnessUntil_{}, brightnessOwner_{};
    uint64_t systemNext_{UINT64_MAX}, brightnessNext_{UINT64_MAX};
    Error brightnessError_{Error::ok};
    Error muteError_{Error::ok};

    struct Countdown {
        enum class State : uint8_t { ready, running, paused, elapsed };
        State state{State::ready};
        uint32_t duration{300000}, remaining{duration}, alertBudget{};
        uint64_t deadline{UINT64_MAX};
        uint32_t left(uint64_t at) const;
        Error run(uint64_t at, uint32_t ms);
    } timer_;
    Error timerRead(std::string_view, AppReply &);
    Error timerEdit(std::string_view);

    // Day numbers count local calendar days since 1970. A zero day is disarmed.
    struct Alarm {
        uint16_t minute{};
        uint8_t days{}; // Monday = bit 0, zero = once.
        bool present{};
        uint32_t day{}; // Pending date, recalculated when the local clock moves.
        uint64_t snoozeUtc{};
        // Consecutive scheduled dates share one range, even for weekly alarms.
        struct Range {
            uint16_t first{}, last{};
            bool operator==(const Range &) const = default;
        };
        std::array<Range, 8> processed{}; // Most recently extended range first.
        static constexpr size_t RecordBytes = 16 + 4 * std::tuple_size_v<decltype(processed)>;
        void remember(uint32_t date);
        uint32_t nextPending(uint32_t first) const;
        bool operator==(const Alarm &) const = default;
    };
    using Alarms = std::array<Alarm, 3>;
    Alarms alarms_{};
    uint64_t alarmNext_{UINT64_MAX}, ringUntil_{}, beepAt_{};
    // Timer and alarm controls never share a single touch target simultaneously.
    static constexpr uint8_t TimerRing = 0x80;
    uint8_t ringing_{}; // Alarm slot mask or TimerRing.
    uint16_t ringMinute_{};
    Error alarmStorage_{Error::ok}, alarmAudio_{Error::ok};
    bool alarmReadOnly_{}, snoozeFailed_{};
    Error loadAlarms();
    Error commitAlarms(const Alarms &);
    bool alarmClock(uint64_t at, uint64_t &utc, int &offset) const;
    Error alarmRead(std::string_view, AppReply &);
    Error alarmEdit(std::string_view);
    void alarmTick(uint64_t);
    bool alarmVisible() const;
    Error dismissAlarm(bool snooze);
    void alarmBindings(Values &) const;
    IconCache icons_{platform_.read_only_factory};
    Values settings_, theme_, locale_;
    struct PowerPolicy {
        std::string_view name;
        unsigned brightnessCap;
        bool pauseBackground{};
        bool watchOnly{};
        bool quietApps{};
        bool performance{};
        bool simplifyUi{};
    };
    static constexpr std::string_view PowerAction = "power:";
    static const std::array<PowerPolicy, 5> PowerProfiles;
    static const PowerPolicy *findPowerProfile(std::string_view name);
    const PowerPolicy *power_{&PowerProfiles.front()};
    const PowerPolicy &powerPolicy() const {
        return *power_;
    }
    Error setPowerProfile(std::string_view name);
    Error showWatchOnlyClock(bool keepSettings = false);
    void restoreForeground(const std::string &id, const std::string &component, bool splash);
    EventBus events_;
    std::vector<PermissionRecord> grants_;
    uint64_t epoch_{}, base_{}, lastSave_{}, nextEpochSave_{UINT64_MAX};
    uint64_t lastSyncUtc_{};
    Error lastSyncStorage_{Error::ok};
    const char *timeSource() const;
    Error loadLastSync();
    void confirmTimeSync();
    std::string lastSyncDate() const;
    uint64_t epochWrites_{}, epochWriteErrors_{};
    uint32_t epochFailures_{};
    void checkpointEpoch();
    struct CompanionState {
        double cpu{}, ram{};
        uint64_t at{}, providerSession{}, consumerGeneration{};
        bool valid{};
    } companion_;
    struct CompanionSubscriber {
        uint64_t session{}, sentGeneration{}, sentAt{};
        bool sent{};
    };
    std::array<CompanionSubscriber, 4> companionSubscribers_{};
    uint64_t demandGeneration_{1}, demandRuntime_{~uint64_t(0)}, demandCatalog_{~uint64_t(0)},
        boundProvider_{}, boundGeneration_{}, sampleAt_{}, boundAt_{};
    CompanionDemand demand_{CompanionDemand::no_consumer};
    bool sampleReceived_{};
    void refreshCompanionDemand();
    Error handleCompanion(Method method, Reader &input, Session &session);
    Error lastLogicError_{Error::ok}, lastBlePolicyError_{Error::ok};
    LuaDiagnostic lastDiagnostic_{};
    std::string lastLogicPackage_, lastLogicComponent_;
    uint64_t privateWriteAt_{};
    bool privateWritten_{};
    bool isSystemClock() const;
    bool clockShowsSeconds() const;
    uint64_t clockRedrawDeadline(uint64_t at, DisplayState display) const;
    uint64_t renderedTime_{~uint64_t(0)};
    uint64_t startupGeneration_{}, startupUntil_{UINT64_MAX};
    Error calendarCall(bool read, std::string_view request, AppReply &);
    struct CalendarView {
        uint32_t date{}; // Local YYYYMMDD carried between factory calendar views.
        uint8_t slot{};
        int minute{-1};
        std::string title;
    } calendar_;
    std::unique_ptr<Values> calendarRecords_; // Exists only while loading a calendar view.
    std::string pendingUiAction_, pendingUiValue_;
    uint64_t pendingUiGeneration_{}, notifiedCatalog_{UINT64_MAX};
    void applyUiAction();
    struct PreviewTap {
        InputEvent down, up;
        MoveBounds bounds;
        bool visitedTrack{};
    };
    struct LauncherPreview {
        FlintRender::Scene scene;
        std::array<uint8_t, 32> digest{};
        uint64_t catalog{};
    };
    struct PreparedLauncher {
        LauncherPreview target;
        Runtime::LauncherCode code;
    };
    std::unique_ptr<PreparedLauncher> launcherPreview_;
    uint64_t previewAttempt_{UINT64_MAX};
    bool launcherIdle() const;
    void publishProvider(Values &target, Values &&candidate);
    void invalidateLauncherPreview();
    void launchPreview(Installed &launcher, File &file, Package &package,
        Runtime::LauncherCode *prepare = nullptr);
    void loadPreview();
    struct EdgeNavigation {
        HostBinding host;
        std::unique_ptr<Runtime> preview;
        FlintRender::Scene source;
        LauncherPreview target;
        uint64_t generation{}, at{}, sampleAt{}, started{}, nextFrame{}, integratedAt{};
        int64_t position{280000}, springVelocity{};
        int pointer{-1}, startX{}, origin{280}, offset{280}, from{280}, targetX{280}, lastX{},
            velocity{};
        bool targetRendered{}, settling{}, commit{}, dirty{}, instant{};
        uint64_t previewCatalog{}, owner{};
        int shownOffset{280};
        std::optional<PreviewTap> tap;
    };
    std::unique_ptr<EdgeNavigation> edge_;
    struct LauncherHandoff {
        uint64_t previous{}, owner{}, since{};
    } launcherHandoff_;
    void finishEdge(uint64_t at);
    // Clock and app navigation are mutually exclusive. Retain one press, never a move queue.
    struct NavigationContact {
        uint64_t owner, at;
        int32_t value;
        int16_t x, y;
        uint8_t pointer;
        bool moved{}, forwarded{}, holdCancelled{};
        // A deferred tap is bounded to 8 px. The largest diagonal
        // component is 11 px for the calendar's circular threshold.
        static constexpr uint8_t Outside = 15;
        uint8_t left : 4 {}, right : 4 {}, above : 4 {}, below : 4 {};
        uint8_t sumLow : 4 {}, sumHigh : 4 {}, diffLow : 4 {}, diffHigh : 4 {};
        void trackTap(const InputEvent &event);
        InputEvent down(uint64_t generation) const {
            return {InputKind::touch_down, value, generation, x, y, pointer, at};
        }
    };
    static_assert(sizeof(std::optional<NavigationContact>) <= sizeof(std::optional<InputEvent>));
    std::optional<NavigationContact> navigationContact_;
    struct ClockChooser {
        struct Face {
            std::string target, name;
        };
        // A single auxiliary runtime alternates between the factory widget and the face.
        Runtime view;
        std::array<Face, 12> page;
        size_t first{}, count{}, index{}, stock{SIZE_MAX};
        uint64_t owner{}, revision{};
        uint64_t previewEpoch{};
        std::optional<int> previewOffset;
        std::string current;
        Error error{Error::ok};
        bool preview{}, dirty{true};
        const Face &face() const {
            return page[index - first];
        }
        bool selected() const {
            return face().target == current;
        }
        std::string name() const {
            return index == stock ? "FlinT Spark" : face().name;
        }
    };
    std::unique_ptr<ClockChooser> chooser_;
    uint64_t clockHoldDeadline() const;
    Error openChooser();
    bool chooserPage(size_t index);
    Error loadChooserApp();
    Error chooserInput(InputEvent event);
    void closeChooser();
    bool chooserValid() const;
    bool chooserDone() const;
    std::string chooserError() const;
    Error previewClock();
    Error utcOffset(int &minutes) const;
    Error chooserRender(FlintRender::Scene &scene);
    Runtime &drawingRuntime();
    void fillBindings(Values &values, const Runtime &source, uint64_t epoch, bool metrics);
    enum class QuickAction : uint8_t {
        none,
        open,
        close,
        economy,
        balanced,
        level,
        automatic,
        sound,
        settings,
        tools,
        light,
        lock,
        unlock,
        brightness,
        darker,
        brighter,
        home,
        manual,
        year,
        month,
        day,
        hour,
        minute,
        period,
        minus,
        plus,
        review,
        apply
    };
    struct ManualClock {
        enum class Page : uint8_t { edit, confirm, range, retry, waiting, partial };
        // In QuickAction order, from year through minute. Hours are always 0..23.
        uint16_t value[5]{};
        int16_t offset{};
        QuickAction field{QuickAction::minute};
        Page page{};
        uint8_t format{};
        bool twelve : 1 {}, initial : 1 {};
        QuickAction dateField(unsigned column) const;
        bool canStep(bool plus) const;
        uint64_t utc() const;
        bool confirming() const {
            return page == Page::confirm || page == Page::retry;
        }
    };
    void beginManual();
    void discardManual();
    void manualTick(QuickAction action);
    Error manualRender(FlintRender::Scene &scene);
    QuickAction manualHit(int x, int y) const;
    struct QuickPanel {
        uint64_t owner{}, releaseAt{UINT64_MAX};
        QuickAction page{}, pressed{}, pending{};
        BleLinkState bleState{};
        bool slider : 1 {}, ready : 1 {}, automaticAvailable : 1 {}, settingsAvailable : 1 {};
        // Zero means follow policy (level) or no captured vertical gesture (drag).
        uint8_t lightLevel{}, lightStart{}, lightDrag{}, level{}; // Percent, at most 100.
        Error error{};
        ManualClock clock;
    } quick_;
    Error clockInput(InputEvent event);
    Error quickInput(InputEvent event);
    bool quickValid() const;
    bool brightnessEditorVisible() const;
    bool brightnessAutomatic() const;
    unsigned savedBrightness(bool automatic) const;
    std::string brightnessHint(bool ru) const;
    std::string brightnessNow() const;
    Error brightnessRender(FlintRender::Scene &scene);
    void cancelQuickContact();
    void closeQuick();
    void quickTick();
    Error quickRender(FlintRender::Scene &scene);
    QuickAction quickHit(int x, int y) const;
    void quickSettingChanged(QuickAction first, QuickAction second);
    int quickSliderSpan() const {
        return quick_.automaticAvailable ? 144 : 222;
    }
    Error homeInput(InputEvent event);
    Error edgeInput(InputEvent event);
    bool edgeTick();
    Error edgeRender(FlintRender::Scene &scene);
    enum class OperationPhase {
        receiving,
        verifying,
        publishing,
        removing,
        complete,
        failed,
        interrupted
    };
    struct LauncherRow {
        std::string name, target;
        const char *label{};
    };
    static LauncherRow launcherRow(const Installed &app, const ComponentInfo &component);
    std::string launcherLabel(const LauncherRow &item, int width) const;
    enum class DetailAction { none, back, request, confirm, cancel, close };
    struct LauncherDetails {
        uint64_t generation{}, revision{};
        LauncherRow row;
        std::string publisher, path;
        uint32_t version{};
        bool factory{};
        DetailAction pending{};
        Error result{};
        bool removed{};
    };
    LauncherDetails details_;
    // Launcher details and manual clock presentations are mutually exclusive.
    uint64_t modalFrame_{uint64_t{1} << 62}, presentedAt_{UINT64_MAX};
    bool showingDetails() const;
    void closeDetails();
    bool detailsPage(std::string_view page);
    bool removableTarget() const;
    void detailsTick();
    Error detailsRender(FlintRender::Scene &scene);
    DetailAction detailsHit(int x, int y) const;
    void checkDetails();
    Error detailsInput(InputEvent event);
    Error showDetails(std::string_view target);
    std::unique_ptr<Runtime> presentation_;
    OperationPhase operationPhase_{OperationPhase::complete};
    uint64_t operationOwner_{}, operationUntil_{UINT64_MAX}, operationPaintAt_{};
    uint32_t operationDone_{}, operationTotal_{};
    Error operationError_{Error::ok};
    bool operationRemoving_{}, operationDirty_{};
    bool notice_{};
    int16_t presentationX_{}, presentationY_{};
    int presentationPointer_{-1};
    bool transferCancelled_{};
    int32_t pairingShown_{-1};
    std::string noticeKey_, noticeSubject_, noticeDetail_, noticeScope_;
    bool presentation(std::string_view package, std::string_view component = "main");
    void notice(
        std::string_view key, std::string subject, std::string detail = {}, std::string scope = {});
    static std::string uiText(std::string text, int width = 224);
    void operationUpdate(
        OperationPhase phase, uint32_t done, uint32_t total, Error error = Error::ok);
    bool operationTick(bool deferredBrightness);
    Error operationRender(FlintRender::Scene &scene);
    Error appCall(HostBinding &, AppService service, std::string_view key, std::string_view value,
        AppReply &reply);
    Error checkForegroundFrame();
    Error recoverRoles();
    Error selectForegroundRole(Role role, std::string_view selection);
    Error activateRole(Role role, std::string_view selection = {});
    unsigned nextScreenTimeout() const;
    Error persistSettings();
    Error prepareSettings(class PendingWrite &write) const;
    Error persistGrants(std::string_view exclude = {});
    void retirePackage(std::string_view id);
    void refreshProviders(std::string_view id, PreparedInstall *prepared = nullptr);
    Error removePackage(std::string_view id, bool recovering);
    void discardInvalidTransfer(Error error);
    Principal metricPrincipal_{};
    uint64_t metricRuntime_{~uint64_t(0)}, metricCatalog_{~uint64_t(0)};
    bool metricIdentityValid_{}, metricFactory_{};
    Runtime::LauncherPosition launcherPosition_;
    const Runtime::LauncherPosition *launcherStart(const Installed &app);
    void rememberLauncher();
    // Catalog lookup window, independent of the user's visible rows.
    std::array<LauncherRow, 8> launcherRows_;
    uint32_t launcherFirst_{}, launcherCount_{};
    std::string launcher_;
    uint64_t launcherCatalog_{~uint64_t(0)};
    void prepareLauncher(
        uint32_t first, const std::function<void(const Installed &)> &onPackage = {});
    bool canReceiveMetrics(uint64_t providerSession = 0);
    Error receiveMetrics(Reader &input, const Session &session);
    Values bindings_;
    uint64_t bindingsRuntime_{~uint64_t(0)}, bindingsMinute_{~uint64_t(0)},
        bindingsCatalog_{~uint64_t(0)};
    bool bindingsDirty_{true}, bindingsMetrics_{};
    uint8_t nextLauncherIcon_{};
    bool previewRetry_{};
    Timing requestTiming_, logicTiming_, sceneTiming_, paintTiming_;
    uint64_t requests_{}, requestErrors_{}, metricRequests_{};
    std::unique_ptr<PreparedInstall> install_;
    Frame installRequest_;
    bool installGrantsExcluded_{};
    Error installGrantRestoreError_{};
    std::optional<Frame> installReply_;
    uint64_t installOwner_{}, installSteps_{};
    Timing installTiming_, installPublishTiming_;
    Error beginInstall(const Frame &request, const Session &session);
    void advanceInstall();
    const Values &bindings();

public:
    Core(std::string storage, std::string factory, Platform platform);
    ~Core();
    Error startService(std::string_view package, std::string_view component);
    Error stopService(std::string_view package, ServiceReason reason = ServiceReason::user);
    Error begin();
    Frame handle(const Frame &request, Session &session);
    // Owner-thread dispatch: a deferred install reply is delivered by takeReply().
    std::optional<Frame> process(const Frame &request, Session &session);
    bool takeReply(const Session &session, Frame &reply);
    bool replyReady(const Session &session) const;
    Error launch(std::string_view id, std::string_view component);
    Error scene(FlintRender::Scene &scene);
    // Owner thread, after scene(). Owned snapshot, one-based index across all pages.
    std::optional<ClockChooserState> clockChooserState() const;
    void paint(const FlintRender::Scene &scene, FlintRender::Canvas &canvas);
    // Owner thread, after the display has accepted the complete frame. No scene is retained.
    bool frameAcknowledgementPending() const;
    void notifyFramePresented(const FlintRender::Scene &scene);
    void notifyFrameFailed();
    // Owner thread, between frames only. True consumes one of at most two startup attempts,
    // even on a miss. Recheck input and deadlines before doing more work.
    bool prewarmLauncherIcon();
    // Owner thread only. True means idle work was attempted. The optional non-reentrant
    // probe can defer Lua startup if input arrived during package validation.
    bool prewarmLauncherPreview(bool (*inputPending)() = nullptr);
    void disconnect(Session &session);
    bool takeCompanionEvent(const Session &session, Frame &event);
    uint64_t companionNextWake(const Session &session);
    PackageManager &packages() {
        return packages_;
    }
    Runtime &runtime() {
        return runtime_;
    }
    bool tick();
    Error postInput(InputEvent event);
    // Only for raw samples captured during activation of the visible built-in
    // launcher, before the next tick. Posted input handles never change owners.
    bool continuesLauncherTouch(uint64_t previous, uint64_t at) const;
    // Owner thread. Validated idle interval for the OS display adapter, in seconds.
    unsigned screenTimeoutSeconds() const;
    // Owner-thread alarm or countdown signal for display policy. No hardware wake source is
    // implied.
    bool alarmRinging() const {
        return ringing_ != 0;
    }
    // Owner thread. Consume an active-screen PWR click to dismiss app details or unlock touch.
    // An off-screen click belongs to the display adapter and must wake the panel.
    bool consumePowerButton(DisplayState display);
    // Owner thread, after successful display shutdown only. Does not change app focus or lock.
    void notifyDisplayOff();
    // Owner thread, once on exit from off, before checking brightness restoration.
    void notifyDisplayWake();
    // Do not expose the next ordinary frame until the HAL acknowledges restoration.
    bool brightnessRestorePending() const;
    // Owner thread. Effective motion policy, including the active power profile.
    bool reducedMotion() const;
    // Pass off only after confirmed panel shutdown. Use active while dimming or restoring.
    uint64_t nextWake(DisplayState display = DisplayState::active) const;
    Error lastLogicError() const {
        return lastLogicError_;
    }
    uint64_t now() const;
    const Platform &platform() const {
        return platform_;
    }
};
} // namespace flint
