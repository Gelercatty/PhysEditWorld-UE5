#pragma once

#include "CoreMinimal.h"
#include "Graph/MovieGraphNode.h"
#include "MovieGraphCurrentSequenceDurationNode.generated.h"

UCLASS(BlueprintType)
class SIM_API UMovieGraphCurrentSequenceDurationNode : public UMovieGraphNode
{
	GENERATED_BODY()

public:
	UMovieGraphCurrentSequenceDurationNode();

	static const FName DurationSecondsPinName;

	virtual TArray<FMovieGraphPinProperties> GetOutputPinProperties() const override;
	virtual FString GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext) const override;
	virtual bool GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext, TObjectPtr<UMovieGraphValueContainer>& OutValueContainer) const override;

	UFUNCTION(BlueprintPure, Category="Movie Graph")
	float ResolveCurrentSequenceDurationSeconds(const FMovieGraphTraversalContext& InContext) const;

	virtual void PostLoad() override;
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;

#if WITH_EDITOR
	virtual void PostEditImport() override;
#endif

#if WITH_EDITOR
	virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;
	virtual FText GetMenuCategory() const override;
	virtual FText GetKeywords() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
#endif

private:
	void RefreshPins();
	float ResolveSequenceDurationSecondsInternal(const FMovieGraphTraversalContext* InContext) const;
};
