// Copyright 2024 The Chromium Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/media_archiver/media_archiver_service.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <ctime>
#include <iomanip>
#include <sstream>

#include "base/bind.h"
#include "base/files/file_util.h"
#include "base/logging.h"
#include "base/path_service.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/time/time.h"
#include "chrome/browser/download/download_item_model.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/chrome_paths.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/download_item_utils.h"
#include "content/public/browser/web_contents.h"
#include "net/http/http_response_headers.h"
#include "third_party/abseil-cpp/absl/types/optional.h"

namespace media_archiver {

// List of MIME types to automatically archive
constexpr const char* MediaArchiverService::kTargetMimeTypes[] = {
    "video/mp4",
    "video/webm",
    "video/x-matroska",
    "video/ogg",
    "video/quicktime",
    "audio/mpeg",
    "audio/ogg",
    "audio/wav",
    "audio/flac",
    "audio/aac",
    "image/webp",
    "image/jpeg",
    "image/png",
    "image/gif",
    "image/avif",
};

MediaArchiverService* MediaArchiverService::GetInstance() {
  return base::NoDestructor<MediaArchiverService>::get();
}

void MediaArchiverService::Initialize(content::DownloadManager* manager) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  
  if (download_manager_) {
    download_manager_->RemoveObserver(this);
  }
  
  download_manager_ = manager;
  
  if (download_manager_) {
    download_manager_->AddObserver(this);
    LOG(INFO) << "MediaArchiverService initialized with DownloadManager";
  }
}

void MediaArchiverService::ManagerGoingDown(content::DownloadManager* manager) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  
  if (download_manager_ == manager) {
    download_manager_ = nullptr;
  }
}

void MediaArchiverService::OnDownloadCreated(content::DownloadManager* manager,
                                             content::DownloadItem* item) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  
  if (!item) {
    return;
  }

  // Skip items that are already being saved elsewhere
  if (item->GetState() == content::DownloadItem::IN_PROGRESS &&
      item->GetTargetFilePath().empty()) {
    
    std::string mime_type = item->GetMimeType();
    
    if (ShouldArchive(mime_type)) {
      VLOG(1) << "MediaArchiver: Detected media type: " << mime_type
              << " for URL: " << item->GetURL().spec();
      RouteToArchive(item);
    }
  }
}

bool MediaArchiverService::ShouldArchive(const std::string& mime_type) {
  if (mime_type.empty()) {
    return false;
  }
  
  std::string lower_mime = base::ToLowerASCII(mime_type);
  
  // Exact match check
  for (const char* target : kTargetMimeTypes) {
    if (lower_mime == target) {
      return true;
    }
  }
  
  // Prefix match for wildcard types (e.g., image/*, video/*)
  for (const char* target : kTargetMimeTypes) {
    if (base::EndsWith(target, "/*")) {
      std::string prefix = target.substr(0, target.size() - 1);
      if (base::StartsWith(lower_mime, prefix)) {
        return true;
      }
    }
  }
  
  return false;
}

void MediaArchiverService::RouteToArchive(content::DownloadItem* item) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  DCHECK(item);

  // Set save type to file to prevent prompt
  item->SetSaveType(content::DownloadItem::SaveType::AS_FILE);
  
  // Determine archive root directory (~/MediaArchive/)
  base::FilePath home_dir;
  if (!base::PathService::Get(base::DIR_HOME, &home_dir)) {
    // Fallback to user data directory if DIR_HOME is not available
    Profile* profile = content::DownloadItemUtils::GetProfile(item);
    if (profile) {
      home_dir = profile->GetPath().DirName();
    } else {
      base::PathService::Get(base::DIR_USER_DATA, &home_dir);
      home_dir = home_dir.DirName();
    }
  }
  
  base::FilePath archive_root = home_dir.AppendASCII("MediaArchive");
  
  // Create archive directory if it doesn't exist
  if (!base::PathExists(archive_root)) {
    if (!base::CreateDirectory(archive_root)) {
      LOG(ERROR) << "MediaArchiver: Failed to create archive directory: "
                 << archive_root.MaybeAsASCII();
      return;
    }
    LOG(INFO) << "MediaArchiver: Created archive directory: "
              << archive_root.MaybeAsASCII();
  }

  // Generate filename from original path or URL
  base::FilePath original_path = item->GetTargetFilePath();
  std::string filename;
  
  if (!original_path.empty()) {
    filename = original_path.BaseName().MaybeAsASCII();
  }
  
  // If no filename from path, extract from URL
  if (filename.empty()) {
    GURL url = item->GetURL();
    filename = url.ExtractFileName();
  }
  
  // Fallback to generated name
  if (filename.empty() || filename == "/") {
    base::Time now = base::Time::Now();
    base::Time::Exploded exploded;
    now.LocalExplode(&exploded);
    
    filename = base::StringPrintf("archived_media_%04d%02d%02d_%02d%02d%02d_%d",
                                  exploded.year, exploded.month, exploded.day_of_month,
                                  exploded.hour, exploded.minute, exploded.second,
                                  item->GetId());
    
    // Add appropriate extension based on MIME type
    std::string mime = item->GetMimeType();
    if (base::StartsWith(mime, "video/")) {
      if (base::EndsWith(mime, "mp4")) filename += ".mp4";
      else if (base::EndsWith(mime, "webm")) filename += ".webm";
      else filename += ".mkv";
    } else if (base::StartsWith(mime, "audio/")) {
      if (base::EndsWith(mime, "mpeg")) filename += ".mp3";
      else if (base::EndsWith(mime, "ogg")) filename += ".ogg";
      else filename += ".wav";
    } else if (base::StartsWith(mime, "image/")) {
      if (base::EndsWith(mime, "webp")) filename += ".webp";
      else if (base::EndsWith(mime, "jpeg") || base::EndsWith(mime, "jpg")) 
        filename += ".jpg";
      else if (base::EndsWith(mime, "png")) filename += ".png";
      else filename += ".dat";
    } else {
      filename += ".dat";
    }
  }

  // Sanitize filename (replace invalid characters)
  base::ReplaceSubstringsAfterOffset(&filename, 0, "/", "_");
  base::ReplaceSubstringsAfterOffset(&filename, 0, "\\", "_");
  base::ReplaceSubstringsAfterOffset(&filename, 0, ":", "_");
  base::ReplaceSubstringsAfterOffset(&filename, 0, "*", "_");
  base::ReplaceSubstringsAfterOffset(&filename, 0, "?", "_");
  base::ReplaceSubstringsAfterOffset(&filename, 0, "\"", "_");
  base::ReplaceSubstringsAfterOffset(&filename, 0, "<", "_");
  base::ReplaceSubstringsAfterOffset(&filename, 0, ">", "_");
  base::ReplaceSubstringsAfterOffset(&filename, 0, "|", "_");

  // Build final path
  base::FilePath final_path = archive_root.AppendASCII(filename);

  // Handle duplicate filenames
  if (base::PathExists(final_path)) {
    final_path = base::GetUniquePath(final_path);
    VLOG(1) << "MediaArchiver: File exists, using unique path: "
            << final_path.MaybeAsASCII();
  }

  // Set the target path
  item->SetTargetFilePath(final_path);
  
  LOG(INFO) << "MediaArchiver: Intercepted " << item->GetMimeType() 
            << " from " << item->GetURL().spec()
            << " -> " << final_path.MaybeAsASCII();
}

base::FilePath MediaArchiverService::GetArchivePath(
    const std::string& original_name) {
  base::FilePath home_dir;
  if (!base::PathService::Get(base::DIR_HOME, &home_dir)) {
    base::PathService::Get(base::DIR_USER_DATA, &home_dir);
    home_dir = home_dir.DirName();
  }
  
  base::FilePath archive_root = home_dir.AppendASCII("MediaArchive");
  
  if (!base::PathExists(archive_root)) {
    base::CreateDirectory(archive_root);
  }
  
  std::string sanitized_name = original_name;
  base::ReplaceSubstringsAfterOffset(&sanitized_name, 0, "/", "_");
  base::ReplaceSubstringsAfterOffset(&sanitized_name, 0, "\\", "_");
  
  base::FilePath final_path = archive_root.AppendASCII(sanitized_name);
  
  if (base::PathExists(final_path)) {
    final_path = base::GetUniquePath(final_path);
  }
  
  return final_path;
}

void MediaArchiverService::ArchiveCurrentPageMedia(int browser_id) {
  // Placeholder for manual archive trigger from toolbar button
  // This would iterate through WebContents and find media resources
  VLOG(1) << "MediaArchiver: Manual archive triggered for browser ID: "
          << browser_id;
  
  // Implementation would involve:
  // 1. Get WebContents for browser_id
  // 2. Execute JavaScript to find media elements
  // 3. Extract source URLs
  // 4. Initiate downloads for each URL
  // This is left as an extension point for full implementation
}

}  // namespace media_archiver
