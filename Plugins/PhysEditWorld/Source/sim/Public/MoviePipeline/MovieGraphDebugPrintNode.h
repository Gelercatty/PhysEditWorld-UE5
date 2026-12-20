#pragma once

#include "CoreMinimal.h"
#include "Graph/MovieGraphNode.h"
#include "MovieGraphDebugPrintNode.generated.h"

class UMovieGraphValueContainer;

UCLASS(Abstract)
class SIM_API UMovieGraphDebugPrintNodeBase : public UMovieGraphNode
{
	GENERATED_BODY()

public:
	static const FName ValuePinName;

	virtual TArray<FMovieGraphPinProperties> GetInputPinProperties() const override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Debug")
	FString Label;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Debug")
	bool bLogOnlyOnValueChange = true;

#if WITH_EDITOR
	virtual FText GetMenuCategory() const override;
	virtual FText GetKeywords() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
#endif

protected:
	bool ResolveConnectedInputValue(const FMovieGraphTraversalContext* InContext, FString& OutResolvedValue, FMovieGraphPinProperties& OutSourcePinProperties) const;
	void LogConvertedValue(const TCHAR* InTargetTypeLabel, const FString& InRawValue, const FString& InConvertedValue, bool bWasConversionSuccessful, const FMovieGraphPinProperties& InSourcePinProperties) const;
	static bool TryConvertResolvedValueToFloat(const FString& InResolvedValue, const FMovieGraphPinProperties& InSourcePinProperties, float& OutValue);
	static bool TryConvertResolvedValueToInt32(const FString& InResolvedValue, const FMovieGraphPinProperties& InSourcePinProperties, int32& OutValue);

private:
	static FString DescribeSourceType(const FMovieGraphPinProperties& InSourcePinProperties);
	bool ShouldLogPayload(const FString& InPayload) const;

private:
	mutable FString LastLoggedPayload;
	mutable bool bHasLoggedPayload = false;
};

UCLASS(BlueprintType)
class SIM_API UMovieGraphDebugPrintFloatNode : public UMovieGraphDebugPrintNodeBase
{
	GENERATED_BODY()

public:
	virtual TArray<FMovieGraphPinProperties> GetOutputPinProperties() const override;
	virtual FString GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext) const override;
	virtual bool GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext, TObjectPtr<UMovieGraphValueContainer>& OutValueContainer) const override;

#if WITH_EDITOR
	virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;
#endif

private:
	bool BuildResolvedFloatValue(const FMovieGraphTraversalContext* InContext, float& OutValue) const;
};

UCLASS(BlueprintType)
class SIM_API UMovieGraphDebugPrintIntNode : public UMovieGraphDebugPrintNodeBase
{
	GENERATED_BODY()

public:
	virtual TArray<FMovieGraphPinProperties> GetOutputPinProperties() const override;
	virtual FString GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext) const override;
	virtual bool GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext, TObjectPtr<UMovieGraphValueContainer>& OutValueContainer) const override;

#if WITH_EDITOR
	virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;
#endif

private:
	bool BuildResolvedIntValue(const FMovieGraphTraversalContext* InContext, int32& OutValue) const;
};
