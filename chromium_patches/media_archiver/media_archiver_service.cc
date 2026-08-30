#include "chrome/browser/media_archiver/media_archiver_service.h"

#include <algorithm>
#include <cctype>
#include <string>

#include "base/bind.h"
#include "base/files/file_util.h"
#include "base/logging.h"
#include "base/path_service.h"
#include "base/strings/string_util.h"
#include "base/strings/string_number_conversions.h"
#include "chrome/common/chrome_paths.h"
#include "content/public/browser/download_item_utils.h"
#include "net/http/http_response_headers.h"

namespace media_archiver {

// Static member definition.
constexpr const char* MediaArchiverService::kTargetMimeTypes[];

MediaArchiverService* MediaArchiverService::GetInstance() {
  return base::NoDestructor<MediaArchiverService>::get();
}

void MediaArchiverService::Initialize(content::DownloadManager* manager) {
  if (download_manager_) {
    download_manager_->RemoveObserver(this);
  }
  download_manager_ = manager;
  if (download_manager_) {
    download_manager_->AddObserver(this);
  }
}

void MediaArchiverService::ManagerGoingDown(content::DownloadManager* manager) {
  download_manager_ = nullptr;
}

void MediaArchiverService::OnDownloadCreated(content::DownloadManager* manager,
                                             content::DownloadItem* item) {
  if (!item)
    return;

  // Only intercept completed downloads with valid MIME types.
  std::string mime_type = item->GetMimeType();
  if (ShouldArchive(mime_type)) {
    RouteToArchive(item);
  }
}

bool MediaArchiverService::ShouldArchive(const std::string& mime_type) {
  if (mime_type.empty())
    return false;

  std::string lower_mime = base::ToLowerASCII(mime_type);

  for (const char* target : kTargetMimeTypes) {
    std::string target_str(target);

    // Exact match.
    if (lower_mime == target_str)
      return true;

    // Wildcard match for image/*, video/*, etc.
    if (target_str.ends_with("/*")) {
      std::string prefix = target_str.substr(0, target_str.size() - 1);
      if (lower_mime.starts_with(prefix))
        return true;
    }
  }

  return false;
}

void MediaArchiverService::RouteToArchive(content::DownloadItem* item) {
  // Set save type to file to avoid prompts.
  item->SetSaveType(content::DownloadItem::SaveType::AS_FILE);

  // Determine the archive root directory: ~/MediaArchive/
  base::FilePath home_dir;
  if (!base::PathService::Get(base::DIR_HOME, &home_dir)) {
    // Fallback to user data directory if home is not available.
    base::PathService::Get(base::DIR_USER_DATA, &home_dir);
  }

  base::FilePath archive_root = home_dir.AppendASCII("MediaArchive");

  // Create the archive directory if it doesn't exist.
  if (!base::PathExists(archive_root)) {
    if (!base::CreateDirectory(archive_root)) {
      LOG(ERROR) << "MediaArchiver: Failed to create archive directory: "
                 << archive_root.MaybeAsASCII();
      return;
    }
  }

  // Generate a unique filename based on the original or a default name.
  base::FilePath original_path = item->GetTargetFilePath();
  std::string filename = original_path.BaseName().MaybeAsASCII();

  if (filename.empty() || filename == "download") {
    // Generate a default filename with timestamp.
    filename = "media_" + base::NumberToString(item->GetId()) + "_" +
               base::NumberToString(base::Time::Now().ToInternalValue());
  }

  // Sanitize filename: replace problematic characters.
  base::ReplaceSubstringsAfterOffset(&filename, 0, "/", "_");
  base::ReplaceSubstringsAfterOffset(&filename, 0, "\\", "_");
  base::ReplaceSubstringsAfterOffset(&filename, 0, "..", "__");

  // Append appropriate extension based on MIME type if missing.
  std::string mime_type = item->GetMimeType();
  if (filename.find('.') == std::string::npos) {
    if (mime_type.find("video/mp4") != std::string::npos ||
        mime_type.find("video/") != std::string::npos) {
      filename += ".mp4";
    } else if (mime_type.find("audio/mpeg") != std::string::npos) {
      filename += ".mp3";
    } else if (mime_type.find("audio/") != std::string::npos) {
      filename += ".ogg";
    } else if (mime_type.find("image/webp") != std::string::npos) {
      filename += ".webp";
    } else if (mime_type.find("image/jpeg") != std::string::npos) {
      filename += ".jpg";
    } else if (mime_type.find("image/png") != std::string::npos) {
      filename += ".png";
    } else if (mime_type.find("image/") != std::string::npos) {
      filename += ".img";
    }
  }

  base::FilePath final_path = archive_root.AppendASCII(filename);

  // Ensure unique filename if collision exists.
  if (base::PathExists(final_path)) {
    final_path = base::GetUniquePath(final_path);
  }

  // Set the new target path silently.
  item->SetTargetFilePath(final_path);

  LOG(INFO) << "MediaArchiver: Intercepted " << mime_type
            << " -> " << final_path.MaybeAsASCII();
}

base::FilePath MediaArchiverService::GetArchivePath(
    const std::string& original_name) {
  base::FilePath home_dir;
  base::PathService::Get(base::DIR_HOME, &home_dir);
  base::FilePath archive_root = home_dir.AppendASCII("MediaArchive");
  return archive_root.AppendASCII(original_name);
}

}  // namespace media_archiver
