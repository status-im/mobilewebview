#pragma once

#include <QString>

/// Decides which local files a Read Grant opens: one file, or a directory with
/// everything under it (see CONTEXT.md and ADR 0007).
///
/// URLs are taken as engines write them, fully encoded, and read as engines
/// read them, which for some is another file than QUrl names.
namespace ReadGrant {

/// The URL of the directory that holds the file; empty when the URL names none.
QString directoryOf(const QString &fileUrl);

/// Does the granted file or directory cover the file, with links resolved in both?
/// A URL on another drive or share is refused by its text: opening a file on a
/// server sends it the user's credentials.
bool covers(const QString &grantUrl, const QString &fileUrl);

} // namespace ReadGrant
