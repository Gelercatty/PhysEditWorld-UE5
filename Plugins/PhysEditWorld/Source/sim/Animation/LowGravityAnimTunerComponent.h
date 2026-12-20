#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Curves/CurveFloat.h"
#include "LowGravityAnimTunerComponent.generated.h"

class UAnimInstance;
class UCharacterMovementComponent;

UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class SIM_API ULowGravityAnimTunerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	ULowGravityAnimTunerComponent();

	/** Current resolved moon-airborne state after last tick (enter/exit hysteresis applied). */
	UFUNCTION(BlueprintPure, Category="LowGravity|Debug")
	bool IsMoonAirborneActive() const { return bResolvedMoonAirborne; }

protected:
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

public:
	/** Master switch. Keep enabled for unattended dataset render passes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|Runtime")
	bool bEnableAutoTune = true;

	/** If true, only apply overrides while falling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|Runtime")
	bool bOnlyApplyInAir = true;

	/** Airborne hysteresis enter threshold (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|Airborne")
	float EnterAirTimeThreshold = 0.10f;

	/** After landing, require this many seconds on ground before clearing moon-airborne. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|Airborne")
	float ExitGroundHoldSeconds = 0.05f;

	/** Optional vertical speed gate to avoid jitter around ground contact. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|Airborne")
	float EnterVerticalSpeedAbs = 0.0f;

	/** If false, enter condition does not require vertical speed threshold (recommended for low-g). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|Airborne")
	bool bRequireVerticalSpeedGate = false;

	/**
	 * If true (default), when optional curve assets below are unset, uses built-in piecewise-linear maps on
	 * GravityScale in [0.05, 1.0] (values above 1.0 clamp to the 1G endpoint). If false, play rate uses legacy
	 * pow(GravityScale,0.5) and enter-air threshold has no G scaling.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|GravityCurves")
	bool bUseBuiltinGravityRemapping = true;

	/**
	 * Optional override: X = CharacterMovement::GravityScale, Y = absolute MoonPlayRateScale for AnimBP.
	 * If set, replaces built-in / legacy play-rate logic (still Min/Max clamped).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|GravityCurves")
	TObjectPtr<UCurveFloat> MoonPlayRateScaleFromGravityCurve;

	/**
	 * Optional override: X = GravityScale, Y = multiplier on EnterAirTimeThreshold.
	 * If unset and bUseBuiltinGravityRemapping, uses built-in multiplier curve (longer enter time at low G).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|GravityCurves")
	TObjectPtr<UCurveFloat> EnterAirThresholdScaleFromGravityCurve;

	/** If true, pushes CharacterMovement GravityScale to the AnimInstance for Blueprint-side curves / blend spaces. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|GravityCurves")
	bool bWriteGravityScaleToAnimInstance = true;

	/** Anim variable to receive GravityScale (add a float on the ABP). Ignored if name is None. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|GravityCurves")
	FName VarGravityScale = TEXT("LocomotionGravityScale");

	/**
	 * At 1G airborne: MoonPlayRateScale ≈ Base * Rel(1). Keep ~0.22 so airborne stays visibly slower than ground (ground writes 1.0).
	 * Do not set to 1.0 unless you know the AnimBP expects full-speed moon state at 1G.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|Rate")
	float BaseMoonPlayRateScale = 0.22f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|Rate")
	float MinMoonPlayRateScale = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|Rate")
	float MaxMoonPlayRateScale = 0.40f;

	/** MM refresh interval while airborne. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|MM")
	float AirborneMMUpdateInterval = 0.12f;

	/** If true, do not write `MoonMMUpdateInterval` when not in moon-airborne (keeps ABP defaults). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|MM")
	bool bSkipMMIntervalUnlessMoonAirborne = true;

	/** Hard override: directly scales mesh animation playback speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|HardOverride")
	bool bUseGlobalAnimRateScaleOverride = true;

	/**
	 * Mesh-wide playback multiplier while moon-airborne (USkeletalMeshComponent::GlobalAnimRateScale).
	 * Do NOT set this to the same value as MoonPlayRateScale: the AnimBP already applies MoonPlayRateScale
	 * inside Get_DynamicPlayRate / blend stack — doubling would multiply effective speed twice (rate²).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|HardOverride")
	float MoonGlobalAnimRateScale = 0.18f;

	/** Global anim rate when not moon-airborne. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|HardOverride")
	float GroundGlobalAnimRateScale = 1.0f;

	/** Log once if MoonPlayRateScale / bMoonAirborne cannot be written (wrong AnimInstance class or renamed variable). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|Debug")
	bool bLogOnceIfAnimPropertiesMissing = true;

	/** Variable names on ABP_SandboxCharacter to write each tick. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|AnimVars")
	FName VarMoonAirborne = TEXT("bMoonAirborne");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|AnimVars")
	FName VarMoonPlayRateScale = TEXT("MoonPlayRateScale");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|AnimVars")
	FName VarMoonMMUpdateInterval = TEXT("MoonMMUpdateInterval");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LowGravity|AnimVars")
	FName VarMMUpdateAccumulator = TEXT("MMUpdateAccumulator");

private:
	bool bResolvedMoonAirborne = false;

	/** Seconds accumulated while falling (for enter gate). */
	float AirTimeSeconds = 0.0f;

	/** Seconds accumulated on ground while previously moon-airborne (for exit gate). */
	float GroundHoldSeconds = 0.0f;

	bool bLoggedMissingMoonAirborneProp = false;
	bool bLoggedMissingMoonPlayRateProp = false;

	UCharacterMovementComponent* ResolveMovement() const;
	UAnimInstance* ResolveAnimInstance() const;
	float GetEffectiveGravityMultiplier(const UCharacterMovementComponent* MoveComp) const;
	float ComputeTargetPlayRateScale(const UCharacterMovementComponent* MoveComp) const;
	float GetEffectiveEnterAirTimeThreshold(const UCharacterMovementComponent* MoveComp) const;
	bool ShouldResolveMoonAirborne(const UCharacterMovementComponent* MoveComp, float DeltaTime);
	void ApplyAnimOverrides(UAnimInstance* AnimInstance, const UCharacterMovementComponent* MoveComp, float DeltaTime);
	void ApplyMeshAnimRateOverride(bool bMoonAirborne) const;

	static bool SetAnimBool(UAnimInstance* AnimInstance, const FName& VarName, bool Value);
	static bool SetAnimNumber(UAnimInstance* AnimInstance, const FName& VarName, double Value);
};
