#pragma once

#include <QString>

/// Decides which local files a Read Grant opens: one file, or a directory with
/// everything under it (see CONTEXT.md and ADR 0007).
///
/// URLs are taken as the host or the engine wrote them. QUrl repairs a broken
/// one, and then it names another file than the engine opens.
namespace ReadGrant {

/// Can the URL name a local file at all? Told by its text, without the disk.
bool namesFile(const QString &url);

/// The URL of the directory that holds the file.
QString directoryOf(const QString &fileUrl);

/// Does the granted file or directory cover the file, with links resolved in both?
/// A URL on another drive or share is refused by its text: opening a file on a
/// server sends it the user's credentials.
bool covers(const QString &grantUrl, const QString &fileUrl);

} // namespace ReadGrant
