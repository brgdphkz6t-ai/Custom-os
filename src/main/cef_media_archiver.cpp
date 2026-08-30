// C++ URLRequestInterceptor Implementation for CEF (Chromium Embedded Framework)
// This demonstrates native C++ network interception for media archival

#include "include/cef_request.h"
#include "include/cef_resource_handler.h"
#include "include/cef_urlrequest.h"
#include "include/wrapper/cef_helpers.h"

#include <string>
#include <map>
#include <set>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <algorithm>

// Media MIME types to intercept
const std::set<std::string> MEDIA_MIME_TYPES = {
    "video/mp4",
    "video/webm",
    "video/ogg",
    "audio/mpeg",
    "audio/ogg",
    "audio/webm",
    "audio/wav",
    "image/jpeg",
    "image/png",
    "image/webp",
    "image/gif",
    "image/svg+xml"
};

// Structure to hold pending archive metadata
struct PendingArchive {
    std::string url;
    std::string contentType;
    int64_t contentLength;
    std::string fileName;
    std::string filePath;
    std::string sourceDomain;
    std::vector<char> data;
};

// Helper function to check if content type is media
bool IsMediaType(const std::string& contentType) {
    if (contentType.empty()) return false;
    
    // Extract base MIME type (before semicolon)
    size_t semicolonPos = contentType.find(';');
    std::string baseType = (semicolonPos != std::string::npos) 
        ? contentType.substr(0, semicolonPos) 
        : contentType;
    
    // Trim whitespace
    baseType.erase(0, baseType.find_first_not_of(" \t"));
    baseType.erase(baseType.find_last_not_of(" \t") + 1);
    
    // Convert to lowercase
    std::transform(baseType.begin(), baseType.end(), baseType.begin(), ::tolower);
    
    return MEDIA_MIME_TYPES.find(baseType) != MEDIA_MIME_TYPES.end();
}

// Helper function to get file extension from MIME type
std::string GetExtensionFromMimeType(const std::string& mimeType) {
    static const std::map<std::string, std::string> mimeMap = {
        {"video/mp4", "mp4"},
        {"video/webm", "webm"},
        {"video/ogg", "ogv"},
        {"audio/mpeg", "mp3"},
        {"audio/ogg", "oga"},
        {"audio/webm", "weba"},
        {"audio/wav", "wav"},
        {"image/jpeg", "jpg"},
        {"image/png", "png"},
        {"image/webp", "webp"},
        {"image/gif", "gif"},
        {"image/svg+xml", "svg"}
    };
    
    // Extract base MIME type
    size_t semicolonPos = mimeType.find(';');
    std::string baseType = (semicolonPos != std::string::npos)
        ? mimeType.substr(0, semicolonPos)
        : mimeType;
    
    // Trim and lowercase
    baseType.erase(0, baseType.find_first_not_of(" \t"));
    baseType.erase(baseType.find_last_not_of(" \t") + 1);
    std::transform(baseType.begin(), baseType.end(), baseType.begin(), ::tolower);
    
    auto it = mimeMap.find(baseType);
    return (it != mimeMap.end()) ? it->second : "bin";
}

// Simple SHA-256 implementation (in production, use a crypto library like OpenSSL)
std::string GenerateUrlHash(const std::string& url) {
    // Simplified hash - replace with proper SHA-256 in production
    std::hash<std::string> hasher;
    size_t hash = hasher(url);
    
    std::stringstream ss;
    ss << std::hex << std::setfill('0') << std::setw(16) << hash;
    return ss.str();
}

// Custom ResourceHandler that intercepts and archives media
class MediaArchiverResourceHandler : public CefResourceHandler {
public:
    MediaArchiverResourceHandler() 
        : offset_(0), status_code_(200), status_text_("OK") {}
    
    bool Open(CefRefPtr<CefRequest> request,
              bool& handle_request,
              CefRefPtr<CefCallback> callback) override {
        request_ = request;
        url_ = request->GetURL().ToString();
        
        // Check if this is a media request we should archive
        std::string contentType;
        
        // We'll determine content type from response headers in GetResponseHeaders
        handle_request = true;
        callback->Continue();
        return true;
    }
    
    void GetResponseHeaders(CefRefPtr<CefResponse> response,
                            int64_t& response_length,
                            CefString& redirectUrl) override {
        response->SetStatus(status_code_);
        response->SetStatusText(status_text_);
        
        // Set content type from original request if available
        if (!content_type_.empty()) {
            response->SetMimeType(content_type_);
        }
        
        response_length = data_.size();
    }
    
    bool ReadResponse(void* data_out,
                      int bytes_to_read,
                      int& bytes_read,
                      CefRefPtr<CefCallback> callback) override {
        bool has_data = false;
        bytes_read = 0;
        
        if (offset_ < data_.size()) {
            // Calculate how much to read
            size_t remaining = data_.size() - offset_;
            size_t transfer = std::min(static_cast<size_t>(bytes_to_read), remaining);
            
            // Copy data to output buffer
            memcpy(data_out, &data_[offset_], transfer);
            
            offset_ += transfer;
            bytes_read = static_cast<int>(transfer);
            has_data = true;
        }
        
        return has_data;
    }
    
    void Cancel() override {
        // Cleanup if needed
    }
    
    // Methods to set response data (called by interceptor)
    void SetResponseData(const std::vector<char>& data, const std::string& contentType) {
        data_ = data;
        content_type_ = contentType;
        offset_ = 0;
    }
    
    void SetResponseStatus(int statusCode, const std::string& statusText) {
        status_code_ = statusCode;
        status_text_ = statusText;
    }
    
private:
    CefRefPtr<CefRequest> request_;
    std::string url_;
    std::string content_type_;
    std::vector<char> data_;
    size_t offset_;
    int status_code_;
    std::string status_text_;
    
    IMPLEMENT_REFCOUNTING(MediaArchiverResourceHandler);
};

// Request client to handle the actual network request and archive response
class MediaArchiverRequestClient : public CefURLRequestClient {
public:
    MediaArchiverRequestClient(CefRefPtr<CefRequest> request,
                               const std::string& storagePath)
        : request_(request), storagePath_(storagePath) {}
    
    void OnDownloadData(CefRefPtr<CefURLRequest> request,
                        const void* data,
                        size_t data_length) override {
        if (data && data_length > 0) {
            responseData_.insert(responseData_.end(), 
                                static_cast<const char*>(data),
                                static_cast<const char*>(data) + data_length);
        }
    }
    
    void OnRequestComplete(CefRefPtr<CefURLRequest> request) override {
        int status = request->GetRequestStatus();
        
        if (status == UR_SUCCESS && !responseData_.empty()) {
            // Archive the media file
            ArchiveMediaFile();
        }
    }
    
    void OnRedirect(CefRefPtr<CefURLRequest> request,
                    CefRefPtr<CefResponse> response) override {
        // Follow redirects automatically
    }
    
    void OnHeaderReceived(CefRefPtr<CefURLRequest> request,
                          CefRefPtr<CefResponse> response) override {
        contentType_ = response->GetMimeType().ToString();
        contentLength_ = response->GetHeaderInt64("Content-Length");
    }
    
    void GetAuthCredentials(bool isProxy,
                            const CefString& host,
                            int port,
                            const CefString& realm,
                            const CefString& scheme,
                            CefRefPtr<CefAuthCallback> callback) override {
        // No authentication handling for now
        callback->Cancel();
    }
    
    void ArchiveMediaFile() {
        if (!IsMediaType(contentType_)) {
            return;
        }
        
        // Generate filename
        std::string urlHash = GenerateUrlHash(request_->GetURL().ToString());
        std::string extension = GetExtensionFromMimeType(contentType_);
        std::string fileName = urlHash + "." + extension;
        std::string filePath = storagePath_ + "/" + fileName;
        
        // Write to file
        std::ofstream outFile(filePath, std::ios::binary);
        if (outFile.is_open()) {
            outFile.write(responseData_.data(), responseData_.size());
            outFile.close();
            
            // Log success (in production, also save to SQLite database)
            std::cout << "[MediaArchiver] Archived: " << request_->GetURL().ToString()
                      << " -> " << filePath << std::endl;
        }
    }
    
private:
    CefRefPtr<CefRequest> request_;
    std::string storagePath_;
    std::string contentType_;
    int64_t contentLength_ = 0;
    std::vector<char> responseData_;
    
    IMPLEMENT_REFCOUNTING(MediaArchiverRequestClient);
};

// Main interceptor class that hooks into CEF's request lifecycle
class MediaArchiverInterceptor {
public:
    MediaArchiverInterceptor(const std::string& storagePath)
        : storagePath_(storagePath) {}
    
    // Called from CefResourceRequestHandler::GetResourceHandler
    CefRefPtr<CefResourceHandler> InterceptRequest(
        CefRefPtr<CefBrowser> browser,
        CefRefPtr<CefFrame> frame,
        CefRefPtr<CefRequest> request) {
        
        std::string url = request->GetURL().ToString();
        
        // Only intercept HTTP/HTTPS requests
        if (url.find("http://") != 0 && url.find("https://") != 0) {
            return nullptr;
        }
        
        // Create a custom handler that will intercept the response
        CefRefPtr<MediaArchiverResourceHandler> handler = 
            new MediaArchiverResourceHandler();
        
        // Store reference for later completion handling
        pendingHandlers_[url] = handler;
        
        // Also initiate background archival request
        InitiateBackgroundArchival(request);
        
        return handler;
    }
    
    void InitiateBackgroundArchival(CefRefPtr<CefRequest> originalRequest) {
        // Create a copy of the request for background downloading
        CefRefPtr<CefRequest> archiveRequest = originalRequest->Clone();
        
        // Create client that will handle the archival
        CefRefPtr<MediaArchiverRequestClient> client = 
            new MediaArchiverRequestClient(archiveRequest, storagePath_);
        
        // Create URL request (this runs asynchronously)
        CefRefPtr<CefURLRequest> urlRequest = 
            CefURLRequest::Create(archiveRequest, client);
        
        // Store reference to prevent premature deletion
        activeArchives_[originalRequest->GetURL().ToString()] = urlRequest;
    }
    
private:
    std::string storagePath_;
    std::map<std::string, CefRefPtr<MediaArchiverResourceHandler>> pendingHandlers_;
    std::map<std::string, CefRefPtr<CefURLRequest>> activeArchives_;
};

// Example integration with CefClient
// In your CefClient subclass, implement GetResourceRequestHandler:
/*
CefRefPtr<CefResourceRequestHandler> MyClient::GetResourceRequestHandler(
    CefRefPtr<CefBrowser> browser,
    CefRefPtr<CefFrame> frame,
    CefRefPtr<CefRequest> request,
    bool is_navigation,
    bool is_download,
    const CefString& request_initiator,
    bool& disable_default_handling) {
    
    if (mediaArchiver_) {
        return new MediaArchiverResourceRequestHandler(mediaArchiver_);
    }
    
    return nullptr;
}
*/

// ResourceRequestHandler wrapper
class MediaArchiverResourceRequestHandler : public CefResourceRequestHandler {
public:
    MediaArchiverResourceRequestHandler(
        std::shared_ptr<MediaArchiverInterceptor> interceptor)
        : interceptor_(interceptor) {}
    
    CefRefPtr<CefResourceHandler> GetResourceHandler(
        CefRefPtr<CefBrowser> browser,
        CefRefPtr<CefFrame> frame,
        CefRefPtr<CefRequest> request) override {
        return interceptor_->InterceptRequest(browser, frame, request);
    }
    
private:
    std::shared_ptr<MediaArchiverInterceptor> interceptor_;
    
    IMPLEMENT_REFCOUNTING(MediaArchiverResourceRequestHandler);
};

// Usage example in application initialization:
/*
int main(int argc, char* argv[]) {
    CefMainArgs main_args(argc, argv);
    
    // Initialize CEF
    CefSettings settings;
    CefInitialize(main_args, settings, nullptr, nullptr);
    
    // Create media archiver interceptor
    std::string storagePath = "/path/to/media/archive";
    auto archiver = std::make_shared<MediaArchiverInterceptor>(storagePath);
    
    // Set up your CEF client with the archiver
    // ...
    
    // Run CEF message loop
    CefRunMessageLoop();
    
    CefShutdown();
    return 0;
}
*/
