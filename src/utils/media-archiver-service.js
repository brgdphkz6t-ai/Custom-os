const fs = require('fs');
const path = require('path');
const { pipeline } = require('stream');
const crypto = require('crypto');
const sqlite3 = require('sqlite3').verbose();

class MediaArchiverService {
  constructor(options) {
    this.storagePath = options.storagePath;
    this.dbPath = options.dbPath;
    this.db = null;
    this.pendingArchives = new Map(); // url -> metadata
    this.activeStreams = new Map(); // url -> write stream
  }

  async initialize() {
    // Ensure storage directory exists
    if (!fs.existsSync(this.storagePath)) {
      fs.mkdirSync(this.storagePath, { recursive: true });
    }

    // Initialize SQLite database
    await this.initializeDatabase();
    
    console.log('[MediaArchiver] Service initialized', {
      storagePath: this.storagePath,
      dbPath: this.dbPath
    });
  }

  initializeDatabase() {
    return new Promise((resolve, reject) => {
      this.db = new sqlite3.Database(this.dbPath, (err) => {
        if (err) {
          console.error('[MediaArchiver] DB initialization error:', err);
          reject(err);
          return;
        }

        // Create media assets table
        const createTableSQL = `
          CREATE TABLE IF NOT EXISTS media_assets (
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
          
          CREATE INDEX IF NOT EXISTS idx_url ON media_assets(url);
          CREATE INDEX IF NOT EXISTS idx_content_type ON media_assets(content_type);
          CREATE INDEX IF NOT EXISTS idx_archived_at ON media_assets(archived_at);
        `;

        this.db.exec(createTableSQL, (err) => {
          if (err) {
            reject(err);
          } else {
            resolve();
          }
        });
      });
    });
  }

  queueForArchival(details) {
    const url = details.url;
    const contentType = details.responseHeaders?.['content-type']?.[0] || 'application/octet-stream';
    const contentLength = parseInt(details.responseHeaders?.['content-length']?.[0] || '0', 10);
    
    // Generate unique filename based on URL hash
    const urlHash = crypto.createHash('sha256').update(url).digest('hex').substring(0, 16);
    const extension = this.getExtensionFromMimeType(contentType);
    const fileName = `${urlHash}.${extension}`;
    const filePath = path.join(this.storagePath, fileName);

    const metadata = {
      url,
      contentType,
      contentLength,
      filePath,
      fileName,
      checksum: null,
      sourceDomain: new URL(url).hostname,
      startTime: Date.now()
    };

    this.pendingArchives.set(url, metadata);
    
    console.log('[MediaArchiver] Queued for archival:', {
      url: url.substring(0, 80) + '...',
      fileName,
      contentType
    });
  }

  async finalizeArchival(details) {
    const url = details.url;
    const metadata = this.pendingArchives.get(url);
    
    if (!metadata) {
      console.log('[MediaArchiver] No pending archive for:', url);
      return;
    }

    try {
      // Fetch the complete resource for archival (non-blocking to user)
      await this.downloadAndSaveResource(metadata);
      
      // Calculate checksum
      const checksum = await this.calculateFileChecksum(metadata.filePath);
      
      // Save to database
      await this.saveToDatabase({
        ...metadata,
        checksum
      });

      // Clean up
      this.pendingArchives.delete(url);
      
      console.log('[MediaArchiver] Successfully archived:', {
        url: metadata.url.substring(0, 80) + '...',
        filePath: metadata.filePath,
        checksum: checksum.substring(0, 16) + '...'
      });
    } catch (error) {
      console.error('[MediaArchiver] Archival failed:', error);
      this.pendingArchives.delete(url);
    }
  }

  downloadAndSaveResource(metadata) {
    return new Promise((resolve, reject) => {
      // Use Node.js https/http module to fetch in background
      const urlModule = metadata.url.startsWith('https') ? require('https') : require('http');
      
      const request = urlModule.get(metadata.url, (response) => {
        if (response.statusCode !== 200) {
          reject(new Error(`HTTP ${response.statusCode}`));
          return;
        }

        const writeStream = fs.createWriteStream(metadata.filePath);
        
        response.pipe(writeStream);
        
        writeStream.on('finish', () => {
          resolve();
        });
        
        writeStream.on('error', (err) => {
          reject(err);
        });
      });

      request.on('error', (err) => {
        reject(err);
      });

      request.setTimeout(30000, () => {
        request.destroy();
        reject(new Error('Request timeout'));
      });
    });
  }

  calculateFileChecksum(filePath) {
    return new Promise((resolve, reject) => {
      const hash = crypto.createHash('sha256');
      const stream = fs.createReadStream(filePath);
      
      stream.on('data', (chunk) => hash.update(chunk));
      stream.on('end', () => resolve(hash.digest('hex')));
      stream.on('error', reject);
    });
  }

  saveToDatabase(metadata) {
    return new Promise((resolve, reject) => {
      const sql = `
        INSERT OR REPLACE INTO media_assets 
        (url, file_path, content_type, content_length, checksum_sha256, source_domain, metadata)
        VALUES (?, ?, ?, ?, ?, ?, ?)
      `;
      
      const params = [
        metadata.url,
        metadata.filePath,
        metadata.contentType,
        metadata.contentLength,
        metadata.checksum,
        metadata.sourceDomain,
        JSON.stringify({
          originalUrl: metadata.url,
          archivedAt: new Date().toISOString(),
          fileSize: fs.existsSync(metadata.filePath) ? fs.statSync(metadata.filePath).size : 0
        })
      ];

      this.db.run(sql, params, function(err) {
        if (err) {
          reject(err);
        } else {
          resolve(this.lastID);
        }
      });
    });
  }

  getExtensionFromMimeType(mimeType) {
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
    
    // Extract base MIME type (e.g., "video/mp4" from "video/mp4; codecs=...")
    const baseMime = mimeType.split(';')[0].trim().toLowerCase();
    return mimeMap[baseMime] || 'bin';
  }

  async queryAssets(filters = {}) {
    return new Promise((resolve, reject) => {
      let sql = 'SELECT * FROM media_assets WHERE 1=1';
      const params = [];

      if (filters.contentType) {
        sql += ' AND content_type LIKE ?';
        params.push(`%${filters.contentType}%`);
      }

      if (filters.sourceDomain) {
        sql += ' AND source_domain = ?';
        params.push(filters.sourceDomain);
      }

      if (filters.searchQuery) {
        sql += ' AND (url LIKE ? OR file_path LIKE ?)';
        const searchPattern = `%${filters.searchQuery}%`;
        params.push(searchPattern, searchPattern);
      }

      sql += ' ORDER BY archived_at DESC';

      this.db.all(sql, params, (err, rows) => {
        if (err) {
          reject(err);
        } else {
          resolve(rows);
        }
      });
    });
  }

  shutdown() {
    if (this.db) {
      this.db.close((err) => {
        if (err) {
          console.error('[MediaArchiver] Error closing database:', err);
        } else {
          console.log('[MediaArchiver] Database closed');
        }
      });
    }
  }
}

module.exports = MediaArchiverService;
