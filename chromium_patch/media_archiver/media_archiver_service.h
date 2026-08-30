// Copyright 2024 The Chromium Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_MEDIA_ARCHIVER_MEDIA_ARCHIVER_SERVICE_H_
#define CHROME_BROWSER_MEDIA_ARCHIVER_MEDIA_ARCHIVER_SERVICE_H_

#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/no_destruct.h"
#include "base/observer_list.h"
#include "content/public/browser/download_manager.h"

namespace media_archiver {

// Service that automatically archives media files to ~/MediaArchive/
// when they are detected during download/streaming operations.
class MediaArchiverService : public content::DownloadManager::Observer {
 public:
  MediaArchiverService(const MediaArchiverService&) = delete;
  MediaArchiverService& operator=(const MediaArchiverService&) = delete;

  // Returns the singleton instance.
  static MediaArchiverService* GetInstance();

  // Initializes the service with the given DownloadManager.
  void Initialize(content::DownloadManager* manager);

  // content::DownloadManager::Observer overrides:
  void OnDownloadCreated(content::DownloadManager* manager,
                         content::DownloadItem* item) override;
  void ManagerGoingDown(content::DownloadManager* manager) override;

  // Manually trigger archival for a specific URL (called from toolbar button).
  void ArchiveCurrentPageMedia(int browser_id);

 private:
  friend struct base::NoDestructor<MediaArchiverService>;

  MediaArchiverService() = default;
  ~MediaArchiverService() override = default;

  // Checks if the given MIME type should be archived.
  bool ShouldArchive(const std::string& mime_type);

  // Routes the download item to the archive directory.
  void RouteToArchive(content::DownloadItem* item);

  // Generates the final archive path for a file.
  base::FilePath GetArchivePath(const std::string& original_name);

  // Supported MIME types for automatic archiving.
  static constexpr const char* kTargetMimeTypes[];

  content::DownloadManager* download_manager_ = nullptr;
  base::ObserverList<content::DownloadManager::Observer> observers_;
};

}  // namespace media_archiver

#endif  // CHROME_BROWSER_MEDIA_ARCHIVER_MEDIA_ARCHIVER_SERVICE_H_
