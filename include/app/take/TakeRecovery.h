#pragma once

#include <QString>

/// Finishes takes the recorder never got to finalize (a crash or power loss). MKV and FLAC files are
/// stream-copied so they gain an index and a correct header, durations come from what is on disk,
/// and the logs lose a half-written last line.
namespace TakeRecovery {

/// True when `takeDir` holds a readable manifest that was never finalized.
bool needsRecovery(const QString &takeDir);
/// Repairs the take and rewrites its manifest as finalized and recovered. False when there was
/// nothing to recover or the manifest could not be written.
bool recover(const QString &takeDir);

}
