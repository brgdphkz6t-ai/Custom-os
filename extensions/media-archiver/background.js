// Media Archiver Background Service Worker
// Intercepts media requests and archives them to local storage

const MEDIA_MIME_TYPES = [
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

// In-memory cache for pending archives
const pendingArchives = new Map();

// Initialize database using IndexedDB (browser-compatible alternative to SQLite)
let db = null;

async function initializeDatabase() {
  return new Promise((resolve, reject) => {
    const request = indexedDB.open('MediaArchiverDB', 1);
    
    request.onerror = () => reject(request.error);
    request.onsuccess = () => {
      db = request.result;
      resolve(db);
    };
    
    request.onupgradeneeded = (event) => {
      const database = event.target.result;
      
      // Create object store for media assets
      if (!database.objectStoreNames.contains('mediaAssets')) {
        const store = database.createObjectStore('mediaAssets', { keyPath: 'url' });
        store.createIndex('contentType', 'contentType', { unique: false });
        store.createIndex('sourceDomain', 'sourceDomain', { unique: false });
        store.createIndex('archivedAt', 'archivedAt', { unique: false });
      }
    };
  });
}

// Detect media MIME type from Content-Type header
function isMediaType(contentType) {
  if (!contentType) return false;
  
  const normalizedType = contentType.split(';')[0].trim().toLowerCase();
  return MEDIA_MIME_TYPES.some(type => normalizedType === type || normalizedType.startsWith(type));
}

// Extract file extension from MIME type
function getExtensionFromMimeType(mimeType) {
  const mimeMap = {
    'video/mp4': 'mp4',
    'video/webm': 'webm',
    'video/ogg': 'ogv',
    'audio/mpeg': 'mp3',
    'audio/ogg': 'oga',
    'audio/webm': 'weba',
    'audio/wav': 'wav',
    'image/jpeg': 'jpg',
    'image/png': 'png',
    'image/webp': 'webp',
    'image/gif': 'gif',
    'image/svg+xml': 'svg'
  };
  
  const baseMime = mimeType.split(';')[0].trim().toLowerCase();
  return mimeMap[baseMime] || 'bin';
}

// Generate SHA-256 hash for URL
async function generateUrlHash(url) {
  const encoder = new TextEncoder();
  const data = encoder.encode(url);
  const hashBuffer = await crypto.subtle.digest('SHA-256', data);
  const hashArray = Array.from(new Uint8Array(hashBuffer));
  return hashArray.map(b => b.toString(16).padStart(2, '0')).join('').substring(0, 16);
}

// Calculate file checksum
async function calculateFileChecksum(arrayBuffer) {
  const hashBuffer = await crypto.subtle.digest('SHA-256', arrayBuffer);
  const hashArray = Array.from(new Uint8Array(hashBuffer));
  return hashArray.map(b => b.toString(16).padStart(2, '0')).join('');
}

// Queue media for archival when headers are received
chrome.webRequest.onHeadersReceived.addListener(
  async (details) => {
    const contentType = details.responseHeaders?.find(
      h => h.name.toLowerCase() === 'content-type'
    )?.value || '';
    
    if (!isMediaType(contentType) || !details.url.startsWith('http')) {
      return { cancel: false };
    }
    
    console.log('[MediaArchiver] Intercepting media stream:', {
      url: details.url.substring(0, 80) + '...',
      contentType,
      contentLength: details.responseHeaders?.find(
        h => h.name.toLowerCase() === 'content-length'
      )?.value || 'unknown'
    });
    
    // Generate metadata
    const urlHash = await generateUrlHash(details.url);
    const extension = getExtensionFromMimeType(contentType);
    const fileName = `${urlHash}.${extension}`;
    
    const metadata = {
      url: details.url,
      contentType,
      contentLength: parseInt(
        details.responseHeaders?.find(h => h.name.toLowerCase() === 'content-length')?.value || '0',
        10
      ),
      fileName,
      sourceDomain: new URL(details.url).hostname,
      queuedAt: Date.now()
    };
    
    pendingArchives.set(details.url, metadata);
    
    // Continue request without interruption (non-blocking to playback)
    return { cancel: false };
  },
  { urls: ['<all_urls>'] },
  ['blocking', 'responseHeaders']
);

// Archive completed media requests
chrome.webRequest.onCompleted.addListener(
  async (details) => {
    if (details.statusCode !== 200) return;
    
    const metadata = pendingArchives.get(details.url);
    if (!metadata) return;
    
    try {
      console.log('[MediaArchiver] Archiving completed media:', details.url);
      
      // Fetch the complete resource in background
      const response = await fetch(details.url);
      const arrayBuffer = await response.arrayBuffer();
      
      // Calculate checksum
      const checksum = await calculateFileChecksum(arrayBuffer);
      
      // Store in Chrome's file system using downloads API
      const blob = new Blob([arrayBuffer], { type: metadata.contentType });
      
      // Use downloads API to save file
      const downloadUrl = URL.createObjectURL(blob);
      
      chrome.downloads.download({
        url: downloadUrl,
        filename: `media-archive/${metadata.fileName}`,
        saveAs: false,
        conflictAction: 'overwrite'
      }, (downloadId) => {
        console.log('[MediaArchiver] Download initiated:', downloadId);
        URL.revokeObjectURL(downloadUrl);
      });
      
      // Save metadata to IndexedDB
      const assetRecord = {
        url: metadata.url,
        filePath: `media-archive/${metadata.fileName}`,
        contentType: metadata.contentType,
        contentLength: metadata.contentLength,
        checksumSha256: checksum,
        sourceDomain: metadata.sourceDomain,
        archivedAt: new Date().toISOString(),
        lastAccessed: new Date().toISOString(),
        fileSize: arrayBuffer.byteLength
      };
      
      await saveToDatabase(assetRecord);
      
      // Clean up pending archive
      pendingArchives.delete(details.url);
      
      console.log('[MediaArchiver] Successfully archived:', {
        url: metadata.url.substring(0, 80) + '...',
        fileName: metadata.fileName,
        checksum: checksum.substring(0, 16) + '...'
      });
      
      // Notify popup or other parts of extension
      chrome.runtime.sendMessage({
        type: 'MEDIA_ARCHIVED',
        payload: assetRecord
      });
      
    } catch (error) {
      console.error('[MediaArchiver] Archival failed:', error);
      pendingArchives.delete(details.url);
    }
  },
  { urls: ['<all_urls>'] }
);

// Save asset record to IndexedDB
async function saveToDatabase(record) {
  return new Promise((resolve, reject) => {
    if (!db) {
      reject(new Error('Database not initialized'));
      return;
    }
    
    const transaction = db.transaction(['mediaAssets'], 'readwrite');
    const store = transaction.objectStore('mediaAssets');
    const request = store.put(record);
    
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error);
  });
}

// Query assets from database
async function queryAssets(filters = {}) {
  return new Promise((resolve, reject) => {
    if (!db) {
      reject(new Error('Database not initialized'));
      return;
    }
    
    const transaction = db.transaction(['mediaAssets'], 'readonly');
    const store = transaction.objectStore('mediaAssets');
    const request = store.getAll();
    
    request.onsuccess = () => {
      let results = request.result;
      
      // Apply filters
      if (filters.contentType) {
        results = results.filter(r => 
          r.contentType.includes(filters.contentType)
        );
      }
      
      if (filters.sourceDomain) {
        results = results.filter(r => r.sourceDomain === filters.sourceDomain);
      }
      
      if (filters.searchQuery) {
        const query = filters.searchQuery.toLowerCase();
        results = results.filter(r => 
          r.url.toLowerCase().includes(query) || 
          r.filePath.toLowerCase().includes(query)
        );
      }
      
      // Sort by archived date descending
      results.sort((a, b) => new Date(b.archivedAt) - new Date(a.archivedAt));
      
      resolve(results);
    };
    
    request.onerror = () => reject(request.error);
  });
}

// Handle messages from popup or content scripts
chrome.runtime.onMessage.addListener((message, sender, sendResponse) => {
  switch (message.type) {
    case 'QUERY_ASSETS':
      queryAssets(message.filters)
        .then(results => sendResponse({ success: true, data: results }))
        .catch(error => sendResponse({ success: false, error: error.message }));
      return true; // Keep channel open for async response
    
    case 'GET_STATS':
      queryAssets()
        .then(results => {
          const stats = {
            totalAssets: results.length,
            totalSize: results.reduce((sum, r) => sum + (r.fileSize || 0), 0),
            byType: {}
          };
          
          results.forEach(r => {
            const type = r.contentType.split('/')[0];
            stats.byType[type] = (stats.byType[type] || 0) + 1;
          });
          
          sendResponse({ success: true, data: stats });
        })
        .catch(error => sendResponse({ success: false, error: error.message }));
      return true;
    
    default:
      sendResponse({ success: false, error: 'Unknown message type' });
  }
});

// Initialize on service worker startup
initializeDatabase()
  .then(() => {
    console.log('[MediaArchiver] Service worker initialized');
  })
  .catch(error => {
    console.error('[MediaArchiver] Initialization failed:', error);
  });

// Clean up on service worker shutdown
self.addEventListener('unload', () => {
  if (db) {
    db.close();
  }
});
