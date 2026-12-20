#include "Animation/LowGravityAnimTunerComponent.h"

#include "Animation/AnimInstance.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogLowGravityAnimTuner, Log, All);

namespace LowGravityAnimBuiltinCurves
{
/**
 * Cubic relative factor: Rel(G) = G^3.
 * At low G the factor drops sharply, keeping animation very slow.
 * Final MoonPlayRateScale = BaseMoonPlayRateScale * Rel, clamped to [Min,Max].
 *   0.10G → 0.001,  0.25G → 0.016,  0.50G → 0.125,  1.0G → 1.0
 */
static float PlayRateRelativeFactor(float GravityScaleClamped01)
{
	const float G = FMath::Clamp(GravityScaleClamped01, 0.0f, 1.0f);
	return G * G * G;
}

/**
 * Multiplier on EnterAirTimeThreshold; low G → higher multiplier to reduce airborne flicker.
 * Uses inverse cubic: lerp(MaxMul, 1.0, G^3).
 *   0.10G → 1.499,  0.25G → 1.492,  0.50G → 1.438,  1.0G → 1.0
 */
static float EnterAirThresholdMultiplier(float GravityScaleClamped01)
{
	const float G = FMath::Clamp(GravityScaleClamped01, 0.0f, 1.0f);
	constexpr float MaxMul = 1.5f;
	return FMath::Lerp(MaxMul, 1.0f, G * G * G);
}

/** Map movement GravityScale to [0.05,1] for the built-in curves; >1 treated as 1G. */
static float CurveDomainG(float RawGravityScale)
{
	return FMath::Clamp(RawGravityScale, 0.05f, 1.0f);
}
} // namespace LowGravityAnimBuiltinCurves

ULowGravityAnimTunerComponent::ULowGravityAnimTunerComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void ULowGravityAnimTunerComponent::BeginPlay()
{
	Super::BeginPlay();
	bResolvedMoonAirborne = false;
	AirTimeSeconds = 0.0f;
	GroundHoldSeconds = 0.0f;
}

void ULowGravityAnimTunerComponent::TickComponent(
	float DeltaTime,
	ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bEnableAutoTune)
	{
		return;
	}

	UCharacterMovementComponent* MoveComp = ResolveMovement();
	UAnimInstance* AnimInstance = ResolveAnimInstance();
	if (!MoveComp || !AnimInstance)
	{
		return;
	}

	ApplyAnimOverrides(AnimInstance, MoveComp, DeltaTime);
}

UCharacterMovementComponent* ULowGravityAnimTunerComponent::ResolveMovement() const
{
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	return Character ? Character->GetCharacterMovement() : nullptr;
}

UAnimInstance* ULowGravityAnimTunerComponent::ResolveAnimInstance() const
{
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (!Character || !Character->GetMesh())
	{
		return nullptr;
	}
	return Character->GetMesh()->GetAnimInstance();
}

float ULowGravityAnimTunerComponent::GetEffectiveGravityMultiplier(const UCharacterMovementComponent* MoveComp) const
{
	if (!MoveComp)
	{
		return 1.0f;
	}
	const float EffectiveGravityZ = MoveComp->GetGravityZ();
	return FMath::Clamp(FMath::Abs(EffectiveGravityZ / 980.0f), 0.001f, 100.0f);
}

float ULowGravityAnimTunerComponent::ComputeTargetPlayRateScale(const UCharacterMovementComponent* MoveComp) const
{
	const float GravityScale = GetEffectiveGravityMultiplier(MoveComp);
	const float GEval = FMath::Clamp(GravityScale, 0.001f, 100.f);

	if (MoonPlayRateScaleFromGravityCurve)
	{
		const float Y = MoonPlayRateScaleFromGravityCurve->GetFloatValue(GEval);
		return FMath::Clamp(Y, MinMoonPlayRateScale, MaxMoonPlayRateScale);
	}

	if (bUseBuiltinGravityRemapping)
	{
		const float GCurve = LowGravityAnimBuiltinCurves::CurveDomainG(GravityScale);
		const float Rel = LowGravityAnimBuiltinCurves::PlayRateRelativeFactor(GCurve);
		const float Raw = BaseMoonPlayRateScale * Rel;
		return FMath::Clamp(Raw, MinMoonPlayRateScale, MaxMoonPlayRateScale);
	}

	// Legacy: lower gravity -> slower play rate via sqrt.
	const float GravityFactor = FMath::Pow(FMath::Max(GravityScale, 0.05f), 0.5f);
	const float Raw = BaseMoonPlayRateScale * GravityFactor;
	return FMath::Clamp(Raw, MinMoonPlayRateScale, MaxMoonPlayRateScale);
}

float ULowGravityAnimTunerComponent::GetEffectiveEnterAirTimeThreshold(const UCharacterMovementComponent* MoveComp) const
{
	const float RawG = GetEffectiveGravityMultiplier(MoveComp);
	const float GEval = FMath::Clamp(RawG, 0.001f, 100.f);
	float T = EnterAirTimeThreshold;
	if (EnterAirThresholdScaleFromGravityCurve)
	{
		T *= FMath::Max(EnterAirThresholdScaleFromGravityCurve->GetFloatValue(GEval), 0.01f);
	}
	else if (bUseBuiltinGravityRemapping)
	{
		const float GCurve = LowGravityAnimBuiltinCurves::CurveDomainG(RawG);
		T *= LowGravityAnimBuiltinCurves::EnterAirThresholdMultiplier(GCurve);
	}
	return FMath::Max(T, 0.0f);
}

bool ULowGravityAnimTunerComponent::ShouldResolveMoonAirborne(const UCharacterMovementComponent* MoveComp, float DeltaTime)
{
	if (!MoveComp)
	{
		return false;
	}

	const bool bFalling = MoveComp->IsFalling();
	const float AbsVerticalSpeed = FMath::Abs(MoveComp->Velocity.Z);

	if (bFalling)
	{
		AirTimeSeconds += FMath::Max(DeltaTime, 0.0f);
		GroundHoldSeconds = 0.0f;
	}
	else
	{
		AirTimeSeconds = 0.0f;
	}

	if (!bResolvedMoonAirborne)
	{
		GroundHoldSeconds = 0.0f;
		const bool bPassVerticalGate = !bRequireVerticalSpeedGate || AbsVerticalSpeed >= EnterVerticalSpeedAbs;
		const float EnterNeed = GetEffectiveEnterAirTimeThreshold(MoveComp);
		bResolvedMoonAirborne = bFalling
			&& AirTimeSeconds >= EnterNeed
			&& bPassVerticalGate;
	}
	else
	{
		if (bFalling)
		{
			// Stay in moon-airborne while falling.
		}
		else
		{
			GroundHoldSeconds += FMath::Max(DeltaTime, 0.0f);
			bResolvedMoonAirborne = GroundHoldSeconds < ExitGroundHoldSeconds;
		}
	}

	return bResolvedMoonAirborne;
}

void ULowGravityAnimTunerComponent::ApplyAnimOverrides(
	UAnimInstance* AnimInstance,
	const UCharacterMovementComponent* MoveComp,
	float DeltaTime)
{
	const bool bMoonAirborne = ShouldResolveMoonAirborne(MoveComp, DeltaTime);
	const bool bShouldApply = !bOnlyApplyInAir || bMoonAirborne;
	const float ComputedPlay = ComputeTargetPlayRateScale(MoveComp);
	const double TargetPlayRate = bShouldApply ? static_cast<double>(ComputedPlay) : 1.0;
	const double TargetMMInterval = static_cast<double>(AirborneMMUpdateInterval);
	const float GravityScale = GetEffectiveGravityMultiplier(MoveComp);

	if (!SetAnimBool(AnimInstance, VarMoonAirborne, bMoonAirborne))
	{
		if (bLogOnceIfAnimPropertiesMissing && !bLoggedMissingMoonAirborneProp)
		{
			bLoggedMissingMoonAirborneProp = true;
			UE_LOG(
				LogLowGravityAnimTuner,
				Warning,
				TEXT("AnimInstance %s has no bool property '%s'. Moon airborne state will not apply. Use mesh Anim Class = ABP_SandboxCharacter (or matching var names)."),
				*AnimInstance->GetClass()->GetName(),
				*VarMoonAirborne.ToString());
		}
	}
	if (!SetAnimNumber(AnimInstance, VarMoonPlayRateScale, TargetPlayRate))
	{
		if (bLogOnceIfAnimPropertiesMissing && !bLoggedMissingMoonPlayRateProp)
		{
			bLoggedMissingMoonPlayRateProp = true;
			UE_LOG(
				LogLowGravityAnimTuner,
				Warning,
				TEXT("AnimInstance %s has no float/double property '%s'. Moon play rate will not apply."),
				*AnimInstance->GetClass()->GetName(),
				*VarMoonPlayRateScale.ToString());
		}
	}
	if (bWriteGravityScaleToAnimInstance && !VarGravityScale.IsNone())
	{
		SetAnimNumber(AnimInstance, VarGravityScale, static_cast<double>(GravityScale));
	}
	if (bShouldApply || !bSkipMMIntervalUnlessMoonAirborne)
	{
		SetAnimNumber(AnimInstance, VarMoonMMUpdateInterval, TargetMMInterval);
	}
	SetAnimNumber(AnimInstance, VarMMUpdateAccumulator, 0.0);
	ApplyMeshAnimRateOverride(bMoonAirborne);
}

void ULowGravityAnimTunerComponent::ApplyMeshAnimRateOverride(bool bMoonAirborne) const
{
	if (!bUseGlobalAnimRateScaleOverride)
	{
		return;
	}

	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	USkeletalMeshComponent* MeshComp = Character ? Character->GetMesh() : nullptr;
	if (!MeshComp)
	{
		return;
	}

	// Separate from MoonPlayRateScale: AnimBP applies that inside the graph; mesh rate is an extra global dampening.
	const float TargetRate = bMoonAirborne ? MoonGlobalAnimRateScale : GroundGlobalAnimRateScale;
	MeshComp->GlobalAnimRateScale = FMath::Clamp(TargetRate, 0.01f, 4.0f);
}

bool ULowGravityAnimTunerComponent::SetAnimBool(UAnimInstance* AnimInstance, const FName& VarName, bool Value)
{
	if (!AnimInstance || VarName.IsNone())
	{
		return false;
	}

	FProperty* Property = AnimInstance->GetClass()->FindPropertyByName(VarName);
	FBoolProperty* BoolProperty = CastField<FBoolProperty>(Property);
	if (!BoolProperty)
	{
		return false;
	}

	BoolProperty->SetPropertyValue_InContainer(AnimInstance, Value);
	return true;
}

bool ULowGravityAnimTunerComponent::SetAnimNumber(UAnimInstance* AnimInstance, const FName& VarName, double Value)
{
	if (!AnimInstance || VarName.IsNone())
	{
		return false;
	}

	FProperty* Property = AnimInstance->GetClass()->FindPropertyByName(VarName);
	if (!Property)
	{
		return false;
	}

	if (FFloatProperty* FloatProperty = CastField<FFloatProperty>(Property))
	{
		FloatProperty->SetPropertyValue_InContainer(AnimInstance, static_cast<float>(Value));
		return true;
	}

	if (FDoubleProperty* DoubleProperty = CastField<FDoubleProperty>(Property))
	{
		DoubleProperty->SetPropertyValue_InContainer(AnimInstance, Value);
		return true;
	}

	if (FIntProperty* IntProperty = CastField<FIntProperty>(Property))
	{
		IntProperty->SetPropertyValue_InContainer(AnimInstance, static_cast<int32>(Value));
		return true;
	}

	return false;
}
