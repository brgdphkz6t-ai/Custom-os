# Media Archiver - Network Interception Architecture

This repository contains the core architectural code for intercepting media streams in Chromium-based applications (Electron and CEF) and automatically archiving them to local storage with SQLite metadata tracking.

## Project Structure

```
/workspace
├── package.json                          # Electron app configuration
├── src/
│   ├── main/
│   │   ├── main.js                       # Electron main process with webRequest hooks
│   │   └── cef_media_archiver.cpp        # C++ CEF URLRequestInterceptor implementation
│   ├── renderer/
│   │   └── index.html                    # UI dashboard
│   └── utils/
│       └── media-archiver-service.js     # Background service with SQLite integration
└── extensions/
    └── media-archiver/
        ├── manifest.json                 # Chromium extension manifest v3
        └── background.js                 # Service worker for extension
```

## Components

### 1. Electron Implementation (`src/main/main.js`)

Uses Electron's `session.defaultSession.webRequest` API to intercept HTTP responses:

- **onHeadersReceived**: Detects media MIME types in response headers
- **onCompleted**: Triggers archival after successful download
- Non-blocking: Passes through all data to browser without interrupting playback

Supported MIME types:
- Video: `video/mp4`, `video/webm`, `video/ogg`
- Audio: `audio/mpeg`, `audio/ogg`, `audio/webm`, `audio/wav`
- Images: `image/jpeg`, `image/png`, `image/webp`, `image/gif`, `image/svg+xml`

### 2. Background Service (`src/utils/media-archiver-service.js`)

Node.js service that handles the archival pipeline:

- **queueForArchival()**: Stores metadata when headers are received
- **finalizeArchival()**: Downloads complete resource in background
- **downloadAndSaveResource()**: Pipes binary stream to local filesystem
- **calculateFileChecksum()**: Generates SHA-256 hash for integrity verification
- **saveToDatabase()**: Records metadata in SQLite database

SQLite Schema:
```sql
CREATE TABLE media_assets (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  url TEXT UNIQUE NOT NULL,
  file_path TEXT NOT NULL,
  content_type TEXT NOT NULL,
  content_length INTEGER,
  checksum_sha256 TEXT,
  source_domain TEXT,
  archived_at DATETIME DEFAULT CURRENT_TIMESTAMP,
  last_accessed DATETIME DEFAULT CURRENT_TIMESTAMP,
  metadata TEXT
);
```

### 3. Chromium Extension (`extensions/media-archiver/`)

Manifest V3 extension using service workers:

**manifest.json permissions:**
```json
{
  "permissions": [
    "webRequest",
    "downloads",
    "storage",
    "fileSystem",
    "fileSystemProvider"
  ],
  "host_permissions": ["<all_urls>"]
}
```

**background.js features:**
- Uses `chrome.webRequest.onHeadersReceived` with `['blocking', 'responseHeaders']`
- Uses IndexedDB for browser-compatible storage
- chrome.downloads API for file system access
- Message passing for popup communication

### 4. C++ CEF Implementation (`src/main/cef_media_archiver.cpp`)

Native C++ implementation for Chromium Embedded Framework:

- **MediaArchiverInterceptor**: Main class hooking into CEF request lifecycle
- **MediaArchiverResourceHandler**: Custom handler that passes through data while archiving
- **MediaArchiverRequestClient**: Background client that downloads complete resources
- **IsMediaType()**: MIME type detection utility
- **ArchiveMediaFile()**: Writes binary data to filesystem

Integration point:
```cpp
CefRefPtr<CefResourceHandler> GetResourceHandler(
    CefRefPtr<CefBrowser> browser,
    CefRefPtr<CefFrame> frame,
    CefRefPtr<CefRequest> request) {
  return interceptor_->InterceptRequest(browser, frame, request);
}
```

## Key Architectural Decisions

### Non-Blocking Design
All implementations follow a two-phase approach:
1. **Detection Phase**: Intercept headers to detect media types (non-blocking)
2. **Archival Phase**: Download complete resource in background after user has already received it

This ensures:
- No impact on streaming performance
- No interruption to video/audio playback
- User experience remains seamless

### File Naming Strategy
Files are named using SHA-256 hash of the URL (first 16 characters):
- Prevents filename collisions
- Provides deterministic naming
- Avoids exposing original URL structure

### Metadata Tracking
Each archived asset records:
- Original URL for attribution
- Content-Type for proper handling
- File size and checksum for integrity
- Source domain for filtering
- Timestamps for organization

## Installation & Usage

### Electron App
```bash
npm install
npm start
```

### Chromium Extension
1. Open Chrome/Chromium
2. Navigate to `chrome://extensions/`
3. Enable "Developer mode"
4. Click "Load unpacked"
5. Select `extensions/media-archiver/` directory

### CEF Integration
Compile `cef_media_archiver.cpp` with your CEF application and link against CEF libraries.

## Legal & Ethical Considerations

This tool is designed for:
- Personal offline media archival
- Creative Commons assets
- Public domain content
- User's own media files

Users are responsible for ensuring compliance with:
- Copyright laws in their jurisdiction
- Terms of service of websites visited
- Licensing requirements for archived content

## License

MIT License