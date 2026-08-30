# Native Chromium Media Archiver

This repository contains native C++ source code modifications for compiling a custom Chromium browser with built-in media archival capabilities. The browser automatically detects and saves media files (video, audio, images) to `~/MediaArchive/` without user prompts.

## Project Structure

```
/workspace
├── README.md                                    # This file
└── chromium_patches/
    ├── args.gn                                  # Build configuration for custom Chromium build
    ├── toolbar_patch.cc                         # UI patch for "Archive Media" toolbar button
    └── media_archiver/
        ├── BUILD.gn.patch                       # BUILD.gn modifications to compile new sources
        ├── media_archiver_service.h             # Header for native media archiver service
        └── media_archiver_service.cc            # Implementation of automatic media interception
```

## Features

- **Automatic Media Detection**: Intercepts `video/mp4`, `video/webm`, `audio/mpeg`, `audio/ogg`, `image/webp`, `image/jpeg`, `image/png` MIME types
- **Silent Archival**: Routes media files directly to `~/MediaArchive/` without download dialogs
- **Native Toolbar Button**: Adds "Archive Media" button to Chromium toolbar for manual triggering
- **Non-Blocking**: Does not interrupt page loads or media playback
- **Zero Dependencies**: Pure C++ implementation integrated into Chromium source tree

## Files Overview

### 1. Build Configuration (`chromium_patches/args.gn`)

GN build arguments for official Chromium build with custom branding:

```gn
branding_path_component = "custom_media"
google_api_key = ""
google_default_client_name = "MediaArchiver"
google_default_client_version = "1.0"
is_official_build = true
is_debug = false
symbol_level = 0
enable_base_tracing = false
enable_media_router = false
enable_nacl = false
enable_remoting = false
safe_browsing_mode = 0
target_cpu = "x64"
use_lld = true
```

### 2. Media Archiver Service (`chromium_patches/media_archiver/`)

**`media_archiver_service.h`**: Header file defining `MediaArchiverService` class that:
- Inherits from `content::DownloadManager::Observer`
- Implements MIME type detection via `ShouldArchive()`
- Routes downloads to `~/MediaArchive/` via `RouteToArchive()`

**`media_archiver_service.cc`**: Implementation that:
- Hooks into Chrome's `DownloadManager` on browser startup
- Detects media MIME types in `OnDownloadCreated()`
- Automatically sets target path to `~/MediaArchive/<filename>`
- Handles filename collisions with `base::GetUniquePath()`

**`BUILD.gn.patch`**: Modifications to add source files to Chromium build:
```diff
+    "media_archiver/media_archiver_service.h",
+    "media_archiver/media_archiver_service.cc",
```

### 3. Toolbar UI Patch (`chromium_patches/toolbar_patch.cc`)

Modifications to `chrome/browser/ui/toolbar/toolbar_view.*`:
- Adds `archive_button_` member variable
- Creates native button in `Init()` method
- Implements `OnArchiveButtonPressed()` handler
- Integrates with `MediaArchiverService` for manual triggering

## Installation Instructions

### Step 1: Clone Chromium Source

```bash
fetch chromium
cd chromium/src
git checkout <your-branch>
```

### Step 2: Apply Patches

```bash
# Copy media archiver service
cp -r /workspace/chromium_patches/media_archiver chrome/browser/

# Apply BUILD.gn patch
cd chrome/browser
patch -p1 < /workspace/chromium_patches/media_archiver/BUILD.gn.patch

# Apply toolbar modifications manually (see toolbar_patch.cc for exact changes)
# Edit chrome/browser/ui/toolbar/toolbar_view.h
# Edit chrome/browser/ui/toolbar/toolbar_view.cc
```

### Step 3: Update BUILD.gn

Edit `chrome/browser/BUILD.gn` and add to `sources`:
```gn
"media_archiver/media_archiver_service.h",
"media_archiver/media_archiver_service.cc",
```

Ensure dependencies include:
```gn
deps = [
  "//base",
  "//content/public/browser",
  "//net",
  "//ui/views",
]
```

### Step 4: Initialize Browser Main Parts

Edit `chrome/browser/chrome_browser_main.cc`:

In `PostBrowserStart()`:
```cpp
#include "chrome/browser/media_archiver/media_archiver_service.h"

void ChromeBrowserMainParts::PostBrowserStart() {
  // ... existing code ...
  
  content::DownloadManager* dm = browser_context_->GetDownloadManager();
  media_archiver::MediaArchiverService::GetInstance()->Initialize(dm);
}
```

### Step 5: Configure Build

```bash
cd chromium/src
gn gen out/CustomMedia --args="$(cat /workspace/chromium_patches/args.gn)"
```

### Step 6: Compile

```bash
autoninja -C out/CustomMedia chrome
```

Build time: ~30-60 minutes on modern hardware with 16+ cores.

### Step 7: Run

```bash
./out/CustomMedia/chrome
```

The browser will automatically archive media files to `~/MediaArchive/`.

## Supported MIME Types

| Category | MIME Types |
|----------|------------|
| Video | `video/mp4`, `video/webm`, `video/ogg` |
| Audio | `audio/mpeg`, `audio/ogg`, `audio/webm`, `audio/wav` |
| Images | `image/jpeg`, `image/png`, `image/webp`, `image/gif` |

## Technical Details

### Interception Flow

1. User navigates to webpage with media content
2. Media begins loading in browser
3. `DownloadManager` creates download item when response headers arrive
4. `MediaArchiverService::OnDownloadCreated()` is called
5. `ShouldArchive()` checks MIME type against whitelist
6. If match: `RouteToArchive()` sets target path to `~/MediaArchive/`
7. Download completes silently without user interaction

### File Naming

- Original filename preserved when available
- Falls back to `archived_media_<id>` if unknown
- Collisions resolved with numeric suffix via `base::GetUniquePath()`

### Archive Location

Default: `~/MediaArchive/`

Fallback (if HOME not available): `<user_data_dir>/MediaArchive/`

## Legal & Ethical Considerations

This tool is designed for:
- Personal offline media archival
- Creative Commons licensed content
- Public domain materials
- User's own media files

**Users are responsible for:**
- Compliance with copyright laws in their jurisdiction
- Adherence to website terms of service
- Proper licensing of archived content

## Troubleshooting

### Build Fails with Missing Headers

Ensure all Chromium submodules are initialized:
```bash
gclient sync
```

### Toolbar Button Not Appearing

Verify toolbar_patch.cc changes were applied correctly to both `.h` and `.cc` files.

### Media Not Being Archived

Check browser logs for:
```
MediaArchiver: Intercepted <mime-type> -> <path>
```

Enable verbose logging:
```bash
./out/CustomMedia/chrome --v=2
```

## License

MIT License - See LICENSE file for details