#include "MoviePipeline/MovieGraphDebugPrintNode.h"

#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphPin.h"
#include "Graph/MovieGraphValueContainer.h"
#include "Internationalization/Regex.h"
#include "Misc/DefaultValueHelper.h"
#include "UObject/Class.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphDebugPrintNode)

namespace
{
bool TryConvertTextToDouble(const FString& InText, double& OutValue)
{
	FString Trimmed = InText.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return false;
	}

	if ((Trimmed.StartsWith(TEXT("\"")) && Trimmed.EndsWith(TEXT("\"")))
		|| (Trimmed.StartsWith(TEXT("'")) && Trimmed.EndsWith(TEXT("'"))))
	{
		Trimmed = Trimmed.Mid(1, Trimmed.Len() - 2);
	}

	if (Trimmed.Equals(TEXT("true"), ESearchCase::IgnoreCase))
	{
		OutValue = 1.0;
		return true;
	}

	if (Trimmed.Equals(TEXT("false"), ESearchCase::IgnoreCase))
	{
		OutValue = 0.0;
		return true;
	}

	double ParsedDouble = 0.0;
	if (FDefaultValueHelper::ParseDouble(Trimmed, ParsedDouble))
	{
		OutValue = ParsedDouble;
		return true;
	}

	int64 ParsedInt64 = 0;
	if (FDefaultValueHelper::ParseInt64(Trimmed, ParsedInt64))
	{
		OutValue = static_cast<double>(ParsedInt64);
		return true;
	}

	static const FRegexPattern NumericTokenPattern(TEXT("[-+]?(?:\\d*\\.\\d+|\\d+\\.?)(?:[eE][-+]?\\d+)?"));
	FRegexMatcher Matcher(NumericTokenPattern, Trimmed);
	if (Matcher.FindNext())
	{
		const FString NumericToken = Matcher.GetCaptureGroup(0);
		if (FDefaultValueHelper::ParseDouble(NumericToken, ParsedDouble))
		{
			OutValue = ParsedDouble;
			return true;
		}

		if (FDefaultValueHelper::ParseInt64(NumericToken, ParsedInt64))
		{
			OutValue = static_cast<double>(ParsedInt64);
			return true;
		}
	}

	return false;
}

bool TryConvertContainerValueToDouble(const FString& InResolvedValue, const FMovieGraphPinProperties& InSourcePinProperties, double& OutValue)
{
	if (InSourcePinProperties.Type == EMovieGraphValueType::None)
	{
		return TryConvertTextToDouble(InResolvedValue, OutValue);
	}

	TObjectPtr<UMovieGraphValueContainer> ValueContainer = NewObject<UMovieGraphValueContainer>();
	ValueContainer->SetValueType(InSourcePinProperties.Type, const_cast<UObject*>(InSourcePinProperties.TypeObject.Get()));
	if (!ValueContainer->SetValueSerializedString(InResolvedValue))
	{
		return TryConvertTextToDouble(InResolvedValue, OutValue);
	}

	switch (InSourcePinProperties.Type)
	{
	case EMovieGraphValueType::Bool:
	{
		bool bValue = false;
		if (ValueContainer->GetValueBool(bValue))
		{
			OutValue = bValue ? 1.0 : 0.0;
			return true;
		}
		break;
	}
	case EMovieGraphValueType::Byte:
	{
		uint8 Value = 0;
		if (ValueContainer->GetValueByte(Value))
		{
			OutValue = static_cast<double>(Value);
			return true;
		}
		break;
	}
	case EMovieGraphValueType::Int32:
	{
		int32 Value = 0;
		if (ValueContainer->GetValueInt32(Value))
		{
			OutValue = static_cast<double>(Value);
			return true;
		}
		break;
	}
	case EMovieGraphValueType::Int64:
	{
		int64 Value = 0;
		if (ValueContainer->GetValueInt64(Value))
		{
			OutValue = static_cast<double>(Value);
			return true;
		}
		break;
	}
	case EMovieGraphValueType::Float:
	{
		float Value = 0.0f;
		if (ValueContainer->GetValueFloat(Value))
		{
			OutValue = static_cast<double>(Value);
			return true;
		}
		break;
	}
	case EMovieGraphValueType::Double:
	{
		double Value = 0.0;
		if (ValueContainer->GetValueDouble(Value))
		{
			OutValue = Value;
			return true;
		}
		break;
	}
	case EMovieGraphValueType::Enum:
	{
		uint8 Value = 0;
		if (ValueContainer->GetValueEnum(Value))
		{
			OutValue = static_cast<double>(Value);
			return true;
		}
		break;
	}
	case EMovieGraphValueType::Name:
	{
		FName Value;
		if (ValueContainer->GetValueName(Value))
		{
			return TryConvertTextToDouble(Value.ToString(), OutValue);
		}
		break;
	}
	case EMovieGraphValueType::String:
	{
		FString Value;
		if (ValueContainer->GetValueString(Value))
		{
			return TryConvertTextToDouble(Value, OutValue);
		}
		break;
	}
	case EMovieGraphValueType::Text:
	{
		FText Value;
		if (ValueContainer->GetValueText(Value))
		{
			return TryConvertTextToDouble(Value.ToString(), OutValue);
		}
		break;
	}
	default:
		break;
	}

	return TryConvertTextToDouble(InResolvedValue, OutValue);
}
}

const FName UMovieGraphDebugPrintNodeBase::ValuePinName(TEXT("Value"));

TArray<FMovieGraphPinProperties> UMovieGraphDebugPrintNodeBase::GetInputPinProperties() const
{
	TArray<FMovieGraphPinProperties> Properties;
	Properties.Add(FMovieGraphPinProperties::MakeWildcardProperties(ValuePinName));
	return Properties;
}

bool UMovieGraphDebugPrintNodeBase::ResolveConnectedInputValue(const FMovieGraphTraversalContext* InContext, FString& OutResolvedValue, FMovieGraphPinProperties& OutSourcePinProperties) const
{
	if (!InContext)
	{
		return false;
	}

	UMovieGraphPin* InputPin = GetInputPin(ValuePinName, EMovieGraphPinQueryRequirement::BuiltIn);
	if (!InputPin)
	{
		return false;
	}

	FMovieGraphEvaluationContext EvaluationContext;
	EvaluationContext.UserContext = *InContext;
	EvaluationContext.PinBeingFollowed = InputPin;

	TArray<UMovieGraphPin*> ConnectionPath;
	TArray<UMovieGraphPin*> ConnectedValuePins = InputPin->Node->EvaluatePinsToFollow(EvaluationContext);
	while (!ConnectedValuePins.IsEmpty())
	{
		UMovieGraphPin* ConnectedValuePin = ConnectedValuePins[0];
		if (!ConnectedValuePin)
		{
			break;
		}

		if (ConnectionPath.Contains(ConnectedValuePin))
		{
			break;
		}

		const bool bTypeCompatible =
			InputPin->Properties.bIsWildcard
			|| ConnectedValuePin->Properties.bIsWildcard
			|| InputPin->IsTypeCompatibleWith(ConnectedValuePin);

		if (bTypeCompatible && ConnectedValuePin->Node && !ConnectedValuePin->Node->IsDisabled())
		{
			ConnectionPath.Add(ConnectedValuePin);
		}

		EvaluationContext.PinBeingFollowed = ConnectedValuePin;
		ConnectedValuePins = ConnectedValuePin->Node->EvaluatePinsToFollow(EvaluationContext);
	}

	for (int32 Index = ConnectionPath.Num() - 1; Index >= 0; --Index)
	{
		const UMovieGraphPin* ConnectedPin = ConnectionPath[Index];
		const FString ResolvedValue = ConnectedPin->Node->GetResolvedValueForOutputPin(ConnectedPin->Properties.Label, InContext);
		if (ResolvedValue.IsEmpty())
		{
			continue;
		}

		OutResolvedValue = ResolvedValue;
		OutSourcePinProperties = ConnectedPin->Properties;
		return true;
	}

	return false;
}

void UMovieGraphDebugPrintNodeBase::LogConvertedValue(const TCHAR* InTargetTypeLabel, const FString& InRawValue, const FString& InConvertedValue, bool bWasConversionSuccessful, const FMovieGraphPinProperties& InSourcePinProperties) const
{
	const FString EffectiveLabel = Label.IsEmpty() ? GetName() : Label;
	const FString Payload = FString::Printf(
		TEXT("%s|%s|%s|%s|%s"),
		InTargetTypeLabel,
		*EffectiveLabel,
		*DescribeSourceType(InSourcePinProperties),
		*InRawValue,
		*InConvertedValue);

	if (!ShouldLogPayload(Payload))
	{
		return;
	}

	if (bWasConversionSuccessful)
	{
		UE_LOG(LogTemp, Log, TEXT("MovieGraph Debug %s [%s]: source=%s raw=\"%s\" -> %s"),
			InTargetTypeLabel,
			*EffectiveLabel,
			*DescribeSourceType(InSourcePinProperties),
			*InRawValue,
			*InConvertedValue);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("MovieGraph Debug %s [%s]: source=%s raw=\"%s\" -> <unresolved>"),
			InTargetTypeLabel,
			*EffectiveLabel,
			*DescribeSourceType(InSourcePinProperties),
			*InRawValue);
	}
}

bool UMovieGraphDebugPrintNodeBase::TryConvertResolvedValueToFloat(const FString& InResolvedValue, const FMovieGraphPinProperties& InSourcePinProperties, float& OutValue)
{
	double ParsedValue = 0.0;
	if (!TryConvertContainerValueToDouble(InResolvedValue, InSourcePinProperties, ParsedValue) || !FMath::IsFinite(ParsedValue))
	{
		return false;
	}

	OutValue = static_cast<float>(FMath::Clamp(ParsedValue, static_cast<double>(-FLT_MAX), static_cast<double>(FLT_MAX)));
	return true;
}

bool UMovieGraphDebugPrintNodeBase::TryConvertResolvedValueToInt32(const FString& InResolvedValue, const FMovieGraphPinProperties& InSourcePinProperties, int32& OutValue)
{
	double ParsedValue = 0.0;
	if (!TryConvertContainerValueToDouble(InResolvedValue, InSourcePinProperties, ParsedValue) || !FMath::IsFinite(ParsedValue))
	{
		return false;
	}

	const double RoundedValue = FMath::RoundToDouble(ParsedValue);
	OutValue = static_cast<int32>(FMath::Clamp(RoundedValue, static_cast<double>(TNumericLimits<int32>::Min()), static_cast<double>(TNumericLimits<int32>::Max())));
	return true;
}

FString UMovieGraphDebugPrintNodeBase::DescribeSourceType(const FMovieGraphPinProperties& InSourcePinProperties)
{
	if (InSourcePinProperties.bIsBranch)
	{
		return TEXT("Branch");
	}

	if (InSourcePinProperties.bIsWildcard)
	{
		return TEXT("Wildcard");
	}

	const UEnum* ValueTypeEnum = StaticEnum<EMovieGraphValueType>();
	FString TypeName = ValueTypeEnum
		? ValueTypeEnum->GetNameStringByValue(static_cast<int64>(InSourcePinProperties.Type))
		: TEXT("Unknown");

	if (InSourcePinProperties.TypeObject)
	{
		TypeName += FString::Printf(TEXT("(%s)"), *InSourcePinProperties.TypeObject->GetName());
	}

	return TypeName;
}

bool UMovieGraphDebugPrintNodeBase::ShouldLogPayload(const FString& InPayload) const
{
	if (!bLogOnlyOnValueChange)
	{
		return true;
	}

	if (bHasLoggedPayload && LastLoggedPayload == InPayload)
	{
		return false;
	}

	LastLoggedPayload = InPayload;
	bHasLoggedPayload = true;
	return true;
}

#if WITH_EDITOR
FText UMovieGraphDebugPrintNodeBase::GetMenuCategory() const
{
	return NSLOCTEXT("MovieGraphDebugPrintNode", "MenuCategory", "Debug");
}

FText UMovieGraphDebugPrintNodeBase::GetKeywords() const
{
	return NSLOCTEXT("MovieGraphDebugPrintNode", "Keywords", "debug print log console inspect int float value");
}

FLinearColor UMovieGraphDebugPrintNodeBase::GetNodeTitleColor() const
{
	return FLinearColor(0.82f, 0.42f, 0.18f);
}
#endif

TArray<FMovieGraphPinProperties> UMovieGraphDebugPrintFloatNode::GetOutputPinProperties() const
{
	TArray<FMovieGraphPinProperties> Properties;
	Properties.Add(FMovieGraphPinProperties(ValuePinName, EMovieGraphValueType::Float, nullptr, false));
	return Properties;
}

FString UMovieGraphDebugPrintFloatNode::GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext) const
{
	if (InPinName != ValuePinName)
	{
		return FString();
	}

	float Value = 0.0f;
	BuildResolvedFloatValue(InContext, Value);
	return FString::SanitizeFloat(Value);
}

bool UMovieGraphDebugPrintFloatNode::GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext, TObjectPtr<UMovieGraphValueContainer>& OutValueContainer) const
{
	if (InPinName != ValuePinName)
	{
		return false;
	}

	float Value = 0.0f;
	BuildResolvedFloatValue(InContext, Value);

	OutValueContainer = NewObject<UMovieGraphValueContainer>();
	OutValueContainer->SetValueType(EMovieGraphValueType::Float);
	return OutValueContainer->SetValueFloat(Value);
}

bool UMovieGraphDebugPrintFloatNode::BuildResolvedFloatValue(const FMovieGraphTraversalContext* InContext, float& OutValue) const
{
	FString RawValue(TEXT("<unresolved>"));
	FMovieGraphPinProperties SourcePinProperties = FMovieGraphPinProperties::MakeWildcardProperties(ValuePinName);

	const bool bHasInputValue = ResolveConnectedInputValue(InContext, RawValue, SourcePinProperties);
	const bool bWasConversionSuccessful = bHasInputValue && TryConvertResolvedValueToFloat(RawValue, SourcePinProperties, OutValue);
	if (!bWasConversionSuccessful)
	{
		OutValue = 0.0f;
	}

	LogConvertedValue(TEXT("Float"), RawValue, bWasConversionSuccessful ? FString::SanitizeFloat(OutValue) : TEXT("<unresolved>"), bWasConversionSuccessful, SourcePinProperties);
	return bWasConversionSuccessful;
}

#if WITH_EDITOR
FText UMovieGraphDebugPrintFloatNode::GetNodeTitle(const bool bGetDescriptive) const
{
	return NSLOCTEXT("MovieGraphDebugPrintFloatNode", "NodeTitle", "Debug Print Float");
}
#endif

TArray<FMovieGraphPinProperties> UMovieGraphDebugPrintIntNode::GetOutputPinProperties() const
{
	TArray<FMovieGraphPinProperties> Properties;
	Properties.Add(FMovieGraphPinProperties(ValuePinName, EMovieGraphValueType::Int32, nullptr, false));
	return Properties;
}

FString UMovieGraphDebugPrintIntNode::GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext) const
{
	if (InPinName != ValuePinName)
	{
		return FString();
	}

	int32 Value = 0;
	BuildResolvedIntValue(InContext, Value);
	return FString::FromInt(Value);
}

bool UMovieGraphDebugPrintIntNode::GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext, TObjectPtr<UMovieGraphValueContainer>& OutValueContainer) const
{
	if (InPinName != ValuePinName)
	{
		return false;
	}

	int32 Value = 0;
	BuildResolvedIntValue(InContext, Value);

	OutValueContainer = NewObject<UMovieGraphValueContainer>();
	OutValueContainer->SetValueType(EMovieGraphValueType::Int32);
	return OutValueContainer->SetValueInt32(Value);
}

bool UMovieGraphDebugPrintIntNode::BuildResolvedIntValue(const FMovieGraphTraversalContext* InContext, int32& OutValue) const
{
	FString RawValue(TEXT("<unresolved>"));
	FMovieGraphPinProperties SourcePinProperties = FMovieGraphPinProperties::MakeWildcardProperties(ValuePinName);

	const bool bHasInputValue = ResolveConnectedInputValue(InContext, RawValue, SourcePinProperties);
	const bool bWasConversionSuccessful = bHasInputValue && TryConvertResolvedValueToInt32(RawValue, SourcePinProperties, OutValue);
	if (!bWasConversionSuccessful)
	{
		OutValue = 0;
	}

	LogConvertedValue(TEXT("Int"), RawValue, bWasConversionSuccessful ? FString::FromInt(OutValue) : TEXT("<unresolved>"), bWasConversionSuccessful, SourcePinProperties);
	return bWasConversionSuccessful;
}

#if WITH_EDITOR
FText UMovieGraphDebugPrintIntNode::GetNodeTitle(const bool bGetDescriptive) const
{
	return NSLOCTEXT("MovieGraphDebugPrintIntNode", "NodeTitle", "Debug Print Int");
}
#endif
