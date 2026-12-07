// TelemetryPublisherComponent.h — OGS-TS publisher for one vehicle/object.
// Configure transport and cadence in Blueprint; declare channels in
// BeginPlay (declarations lock at the first tick); bind values from C++
// (pull model) or push per tick (Blueprint-friendly). Pose auto-binds to
// the owner root component; UE's frame (LH, X-fwd, Y-right, Z-up) converts
// to the standard's (LH, Z-fwd, X-right, Y-up) in OgsTelemetryFrame.h.
//
// Pause (standard CONVENTIONS C-11): the component ticks even while the
// game is paused, on a real-time clock, so it keeps streaming and reports
// the pause on session.paused. A paused world (SetGamePaused) is detected
// automatically; games that pause another way call SetPaused.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "OgsTelemetry/OgsTelemetryWire.h"
#include "OgsTelemetry/OgsTelemetryFrame.h"
#include "TelemetryPublisherComponent.generated.h"

class FSocket;
class FInternetAddr;

USTRUCT(BlueprintType)
struct FOgsChannelHandle
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) int32 Id = -1;
};

/** What the primary object is (schema ObjectType). Receivers pick a cueing
 *  profile by it: a spacecraft is not a ground vehicle. Ordinals match the
 *  wire enum. */
UENUM(BlueprintType)
enum class EOgsObjectType : uint8
{
    Other = 0,
    Vehicle = 1,
    Aircraft = 2,
    Watercraft = 3,
    Spacecraft = 4,
    Humanoid = 5,
    Camera = 6,
    Creature = 7,
};

UCLASS(ClassGroup = (OGS), meta = (BlueprintSpawnableComponent))
class UTelemetryPublisherComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UTelemetryPublisherComponent();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OGS|Transport")
    FString MulticastGroup = TEXT("239.255.17.17");
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OGS|Transport")
    int32 Port = 40123;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OGS|Transport")
    int32 TTL = 1;
    /// Egress NIC for multicast, as that interface's local IPv4 address
    /// (e.g. "192.168.1.5"). Empty uses the default route's interface — on
    /// a multi-homed host (dedicated servers, VMs, a dev machine with a VPN
    /// adapter) that may have no path to the LAN. Not 127.0.0.1 on the
    /// standard group: the stream would stop leaving this machine
    /// (implementation-udp.md § Network interfaces).
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OGS|Transport")
    FString LocalInterfaceAddress;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OGS|Identity")
    FString GameName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OGS|Identity")
    FString ObjectName = TEXT("player");
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OGS|Identity")
    FString TypeLabel;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OGS|Identity")
    EOgsObjectType ObjectType = EOgsObjectType::Vehicle;
    /** Name of the point the pose describes (default "origin"). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OGS|Identity")
    FString ReferencePoint = TEXT("origin");
    /** Names this instance in receivers' session pickers when more than one
     *  can run on a network ("Rig 2"); the host name is filled in automatically. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OGS|Identity")
    FString InstanceLabel;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OGS|Cadence")
    double MotionHz = 60.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OGS|Cadence")
    double DiscoveryIntervalSeconds = 2.0;

    /// Bind the owner root component's world pose automatically.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OGS|Pose")
    bool bAutoBindRootPose = true;

    /// Report the game as paused (session.paused) while the world is
    /// paused. Games that pause another way call SetPaused; both sources
    /// combine.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OGS|Pause")
    bool bAutoDetectPause = true;

    /// Declare the world's gravity (GetGravityZ — World Settings / physics)
    /// as the session gravity (standard CONVENTIONS C-12), at start and
    /// whenever it changes. An explicit SetGravity stands until then.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OGS|Gravity")
    bool bGravityFromWorld = true;

    /// Declares the session gravity: UE world frame, m/s², pointing the way
    /// gravity pulls (standard gravity is (0, 0, -9.80665)). Straight down
    /// rides as the scalar alone; any other direction also as a vector.
    UFUNCTION(BlueprintCallable, Category = "OGS")
    void SetGravity(FVector Gravity);

    /// Pushes this object's local gravity per frame (UE world frame, m/s²)
    /// for gravity that varies by position or changes faster than
    /// discovery — planet surfaces, rotating habitats. Carried in every
    /// motion frame until ClearLocalGravity; a zero vector is weightless.
    UFUNCTION(BlueprintCallable, Category = "OGS")
    void SetLocalGravity(FVector Gravity);
    UFUNCTION(BlueprintCallable, Category = "OGS")
    void ClearLocalGravity();

    /// The gravity the stream declares for this object (local, else
    /// session; UE world frame, m/s²) — compute SetBodyDynamics' specific
    /// force against it (f = a − g).
    UFUNCTION(BlueprintPure, Category = "OGS")
    FVector GetEffectiveGravity() const;

    /// Reports a pause the engine can't see (a game-managed pause that
    /// leaves the world running). Combines with bAutoDetectPause: the game
    /// is paused if either says so.
    UFUNCTION(BlueprintCallable, Category = "OGS")
    void SetPaused(bool bPaused);
    /// Whether the component is currently reporting a pause.
    UFUNCTION(BlueprintPure, Category = "OGS")
    bool IsReportingPause() const { return bPausedNow; }

    UFUNCTION(BlueprintCallable, Category = "OGS")
    void DeclareInControl();
    UFUNCTION(BlueprintCallable, Category = "OGS")
    void SetInControl(bool bControlling);
    UFUNCTION(BlueprintPure, Category = "OGS")
    bool IsInControl() const { return bInControl; }

    /// Drops every queued and not-yet-sent event - for a host that goes
    /// inactive (respawn, level change) and must not have stale stimuli
    /// reach the receiver afterwards. Pausing does this by itself.
    UFUNCTION(BlueprintCallable, Category = "OGS")
    void ClearEvents();

    /// Datagrams the socket refused (interface down, no route). Telemetry is
    /// lossy by design, so a failed send is counted, not fatal.
    UFUNCTION(BlueprintPure, Category = "OGS")
    int64 GetSendFailures() const { return SendFailures; }

    // ---- declarations (BeginPlay; locked at first tick) ----
    UFUNCTION(BlueprintCallable, Category = "OGS")
    FOgsChannelHandle DeclareChannel(const FString& Name,
                                      const FString& Unit,
                                      double Min = 0, double Max = 0,
                                      bool HasRange = false);
    UFUNCTION(BlueprintCallable, Category = "OGS")
    FOgsChannelHandle DeclareBooleanChannel(const FString& Name);

    // ---- push model (values already in the channel's target unit) ----
    UFUNCTION(BlueprintCallable, Category = "OGS")
    void SetChannel(FOgsChannelHandle Handle, double Value);
    UFUNCTION(BlueprintCallable, Category = "OGS")
    void SetBoolChannel(FOgsChannelHandle Handle, bool Value);

    // ---- body dynamics (native, motion-cueing inputs) ----
    /// Pushes the bodyDynamics variant per tick: specific force in m/s²,
    /// accelerometer-style (f = a − g: +1 g on the up axis at rest — what
    /// an IMU reads), and angular velocity in rad/s, C-4 sense (+x nose-up
    /// pitch, +y nose-right yaw, +z right-side-down roll). Input vectors
    /// use UE's body-axis labels (X surge, Y sway, Z heave) and are
    /// remapped to the standard's (x sway, y heave, z surge) here.
    /// Call ClearBodyDynamics to stop sending the variant (receivers fall
    /// back to deriving rates from pose).
    UFUNCTION(BlueprintCallable, Category = "OGS")
    void SetBodyDynamics(FVector SpecificForce, FVector AngularVelocity);
    UFUNCTION(BlueprintCallable, Category = "OGS")
    void ClearBodyDynamics();

    // ---- pull model (C++; source units convert at bind) ----
    using Getter = TFunction<double()>;
    void BindChannel(const FOgsChannelHandle& Handle, Getter Source,
                     const FString& SourceUnit);
    void BindChannelRaw(const FOgsChannelHandle& Handle, Getter Source);

    UFUNCTION(BlueprintCallable, Category = "OGS")
    void FireEvent(const FString& Name, float Intensity = 1.f,
                   float Duration = 0.f, FVector Direction = FVector::ZeroVector);

    virtual void BeginPlay() override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType,
                               FActorComponentTickFunction* ThisTick) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    struct FBinding
    {
        Getter Get;             // pull (source units) if set
        double Factor = 1.0;    // precomputed source->target
        double Offset = 0.0;    // e.g. degF->degC
        double Pushed = 0;
        bool bBool = false, bBoolValue = false;
    };
    TArray<ogs::telemetry::ChannelDecl> Declarations;
    TArray<FBinding> Bindings;
    // Events enter PendingEvents unstamped and are stamped with the clock of
    // the next tick, so the ~100 ms replay window is measured from a tick (a
    // slow frame cannot age an event out before it was ever sent).
    struct FQueuedEvent
    {
        ogs::telemetry::EventInput Ev;
        double At = 0;
        bool bSent = false;
    };
    TArray<ogs::telemetry::EventInput> PendingEvents;
    TArray<FQueuedEvent> RecentEvents;
    uint32 NextEventId = 1;

    FSocket* Socket = nullptr;
    TSharedPtr<FInternetAddr> Endpoint;
    double LastDiscovery = -1e18, LastMotion = -1e18, LastEventSend = -1e18;

    // Datagram budget (implementation-udp.md): discovery cached as its pages,
    // all sent at the first tick and after any change, then spread across
    // each re-send interval; motion split into parts by a cached plan.
    uint32 Generation = 0;
    FString SentTypeLabel;              // TypeLabel the cached pages declare
    std::vector<std::vector<uint8_t>> DiscoveryPages;
    bool bPagesDirty = true, bSendAllPages = true;
    size_t NextPage = 0;
    std::vector<std::pair<size_t, size_t>> MotionPlan;
    double Clock = 0;
    double ClockOrigin = -1;    // FPlatformTime at the first tick
    int64 SessionStartUnixUs = 0;
    bool bLocked = false;
    FOgsChannelHandle PauseChannel;
    FOgsChannelHandle InControlChannel;
    bool bInControl = true;
    ogs::telemetry::WireBuilder MotionBuilder;
    bool bManualPaused = false, bPausedNow = false;
    bool bEventsPaused = false;   // pause state the event queue last saw
    int64 SendFailures = 0;

    ogs::telemetry::Vec3 BodySpecificForce, BodyAngularVelocity;
    bool bHasBodyDynamics = false;

    ogs::telemetry::Environment Env;    // discovery environment (C-12 gravity)
    ogs::telemetry::Vec3 LocalGravity;  // standard frame, m/s²
    bool bHasLocalGravity = false;
    float LastWorldGravityZ = 0.f;       // cm/s², last declared from the world
    bool bWorldGravityKnown = false;
    void ApplyGravity(const ogs::telemetry::Vec3& StandardGravity);

    void Send(ogs::telemetry::FrameType Type,
             const std::vector<uint8_t>& Datagram);
    void SendDiscovery();
    void RebuildDiscoveryPages();
    void SendMotion();
    void SendEvents();
    void GetCurrentValue(int32 Index, double& OutValue, bool& OutBool) const;

    /// Wire-string conversion table mirroring the C# core's
    /// Conversions.TryGetFactor (ogs-ts-dotnet); returns false for
    /// unknown pairs so the bind can be rejected like the C# throw.
    static bool SourceFactor(const FString& From, const FString& To,
                             double& OutFactor, double& OutOffset);
};
