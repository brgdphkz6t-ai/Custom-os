const { app, BrowserWindow, session } = require('electron');
const path = require('path');
const MediaArchiverService = require('./utils/media-archiver-service');

let mainWindow;
let archiverService;

// Initialize the archiver service
function initializeArchiver() {
  archiverService = new MediaArchiverService({
    storagePath: path.join(app.getPath('userData'), 'media-archive'),
    dbPath: path.join(app.getPath('userData'), 'media-archive.db')
  });
  archiverService.initialize();
}

function createWindow() {
  mainWindow = new BrowserWindow({
    width: 1200,
    height: 800,
    webPreferences: {
      nodeIntegration: false,
      contextIsolation: true,
      webviewTag: true // Enable webview for testing
    }
  });

  mainWindow.loadFile('renderer/index.html');
  
  // Optional: Open DevTools for debugging
  // mainWindow.webContents.openDevTools();
}

// Register the network interceptor
function registerNetworkInterceptor() {
  const mediaMimeTypes = [
    'video/mp4',
    'video/webm',
    'video/ogg',
    'audio/mpeg',
    'audio/ogg',
    'audio/webm',
    'audio/wav',
    'image/jpeg',
    'image/png',
    'image/webp',
    'image/gif',
    'image/svg+xml'
  ];

  // Use sessions to intercept requests
  session.defaultSession.webRequest.onHeadersReceived((details, callback) => {
    const contentType = details.responseHeaders?.['content-type']?.[0] || '';
    
    // Check if this is a media type we want to archive
    const isMediaType = mediaMimeTypes.some(type => 
      contentType.toLowerCase().includes(type)
    );

    if (isMediaType && details.url.startsWith('http')) {
      console.log('[MediaArchiver] Intercepting media stream:', {
        url: details.url,
        contentType: contentType,
        contentLength: details.responseHeaders?.['content-length']?.[0] || 'unknown'
      });

      // Pass through headers unchanged but flag for response interception
      callback({
        cancel: false,
        responseHeaders: details.responseHeaders
      });

      // Trigger async archival (non-blocking)
      archiverService.queueForArchival(details);
    } else {
      callback({ cancel: false });
    }
  });

  // Intercept response bodies
  session.defaultSession.webRequest.onCompleted((details) => {
    const contentType = details.responseHeaders?.['content-type']?.[0] || '';
    
    const isMediaType = mediaMimeTypes.some(type => 
      contentType.toLowerCase().includes(type)
    );

    if (isMediaType && details.statusCode === 200) {
      console.log('[MediaArchiver] Request completed:', details.url);
      archiverService.finalizeArchival(details);
    }
  });
}

app.whenReady().then(() => {
  initializeArchiver();
  registerNetworkInterceptor();
  createWindow();
});

app.on('window-all-closed', () => {
  if (process.platform !== 'darwin') {
    archiverService?.shutdown();
    app.quit();
  }
});

app.on('will-quit', () => {
  archiverService?.shutdown();
});

app.on('activate', () => {
  if (BrowserWindow.getAllWindows().length === 0) {
    createWindow();
  }
});
