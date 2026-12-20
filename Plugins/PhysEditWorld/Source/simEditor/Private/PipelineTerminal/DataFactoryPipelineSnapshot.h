#pragma once

#include "CoreMinimal.h"

namespace DataFactoryPipelineSnapshot
{
	/** Walk Saved/Dataset/batch_jobs_raw and write Saved/Dataset/.pipeline_terminal_view.json (schema v2, matches Python). */
	bool WriteTerminalViewJson();

	/** Collect MRQ queue status and write into the given JSON root object under "mrq_status". */
	void AppendMrqQueueStatus(const TSharedPtr<class FJsonObject>& Root);
}
