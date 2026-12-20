#include "PipelineTerminal/DataFactoryPipelineEditorTick.h"

#include "Containers/Ticker.h"
#include "PipelineTerminal/DataFactoryPipelineSnapshot.h"

namespace
{
	FTSTicker::FDelegateHandle SnapshotTicker;
}

void DataFactoryPipelineEditorTick::Register()
{
	if (SnapshotTicker.IsValid()) return;
	// Monitoring must never cancel an unrelated MRQ executor because of a stale scheduler flag.
	DataFactoryPipelineSnapshot::WriteTerminalViewJson();
	SnapshotTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
	{
		DataFactoryPipelineSnapshot::WriteTerminalViewJson();
		return true;
	}), 2.f);
}

void DataFactoryPipelineEditorTick::Unregister()
{
	if (SnapshotTicker.IsValid())
	{
		FTSTicker::RemoveTicker(SnapshotTicker);
		SnapshotTicker.Reset();
	}
}
