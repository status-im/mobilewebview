#pragma once

#include <QUrl>

/// Decides which local files a Read Grant opens: one file, or a directory with
/// everything under it (see CONTEXT.md and ADR 0007).
namespace ReadGrant {

/// Can the URL name a local file at all? Told by its text, without the disk.
bool namesFile(const QUrl &url);

/// Does the granted file or directory cover the file, with links resolved in both?
/// A file on another drive or network share is refused before anything is opened.
bool covers(const QUrl &grant, const QUrl &file);

} // namespace ReadGrant
