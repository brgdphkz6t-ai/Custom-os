#ifndef CHROME_BROWSER_MEDIA_ARCHIVER_MEDIA_ARCHIVER_SERVICE_H_
#define CHROME_BROWSER_MEDIA_ARCHIVER_MEDIA_ARCHIVER_SERVICE_H_

#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/no_destruct.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/download_item.h"

namespace media_archiver {

// Native Chromium service for automatic media archival.
// Hooks into Chrome's DownloadManager to intercept media files based on MIME type
// and route them to ~/MediaArchive/ without user prompts.
class MediaArchiverService : public content::DownloadManager::Observer {
 public:
  // Singleton accessor.
  static MediaArchiverService* GetInstance();

  // Initialize with the browser's DownloadManager.
  void Initialize(content::DownloadManager* manager);

  // DownloadManager::Observer implementation:
  void OnDownloadCreated(content::DownloadManager* manager,
                         content::DownloadItem* item) override;
  void ManagerGoingDown(content::DownloadManager* manager) override;

 private:
  friend struct base::NoDestructor<MediaArchiverService>;

  MediaArchiverService() = default;
  ~MediaArchiverService() override = default;

  // Check if the given MIME type should be archived.
  bool ShouldArchive(const std::string& mime_type);

  // Route the download item to the archive directory.
  void RouteToArchive(content::DownloadItem* item);

  // Get the target file path in the archive directory.
  base::FilePath GetArchivePath(const std::string& original_name);

  content::DownloadManager* download_manager_ = nullptr;

  // List of MIME types to intercept and archive automatically.
  static constexpr const char* kTargetMimeTypes[] = {
      "video/mp4",
      "video/webm",
      "video/ogg",
      "audio/mpeg",
      "audio/ogg",
      "audio/webm",
      "audio/wav",
      "image/webp",
      "image/jpeg",
      "image/png",
      "image/gif",
      "image/svg+xml"
  };
};

}  // namespace media_archiver

#endif  // CHROME_BROWSER_MEDIA_ARCHIVER_MEDIA_ARCHIVER_SERVICE_H_
