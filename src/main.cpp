// Simple WiFi File Server for FYSETC SD WiFi module (ESP8285/ESP8266)
// Drag-and-drop file upload via web browser - NO WebDAV needed!
// 
// Features:
// - Simple web interface with drag-and-drop file upload
// - List files on SD card
// - Download files
// - Delete files
// - Fast transfer speeds (no WebDAV overhead)

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266mDNS.h>
#include <SPI.h>
#include <SdFat.h>

// Pin definitions for FYSETC board
#define SD_CS     4    // Chip select for SD card
#define MISO_PIN  12
#define MOSI_PIN  13
#define SCLK_PIN  14
#define CS_SENSE  5    // Detect when Marlin uses SPI

// LED on GPIO2
#define LED_PIN   2

// WiFi credentials - will be loaded from SD card SETUP.INI or use defaults
#define DEFAULT_SSID      "YOUR_SSID"
#define DEFAULT_PASSWORD  "YOUR_PASSWORD"

// Server port
#define HTTP_PORT 80

// Globals
SdFat sd;
ESP8266WebServer server(HTTP_PORT);
char wifiSSID[32] = DEFAULT_SSID;
char wifiPASS[64] = DEFAULT_PASSWORD;

// Forward declarations
bool loadConfig();
void handleRoot();
void handleUpload();
void handleList();
void handleDelete();
void handleDownload();
void handleNotFound();
String getMimeType(String path);
String urlDecode(const String& text);
void errorBlink();

// HTML page with drag-and-drop interface
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>FYSETC SD WiFi - File Manager</title>
  <style>
    * { box-sizing: border-box; margin: 0; padding: 0; }
    body { font-family: Arial, sans-serif; background: #f5f5f5; padding: 20px; }
    h1 { color: #333; margin-bottom: 20px; text-align: center; }
    .container { max-width: 900px; margin: 0 auto; }
    
    .upload-zone {
      border: 3px dashed #4CAF50;
      border-radius: 10px;
      padding: 40px;
      text-align: center;
      background: #fff;
      margin-bottom: 20px;
      transition: all 0.3s;
      cursor: pointer;
    }
    .upload-zone.dragover {
      background: #e8f5e9;
      border-color: #2E7D32;
    }
    .upload-zone p { color: #666; font-size: 16px; }
    .upload-zone strong { color: #4CAF50; font-size: 20px; }
    
    .file-list { background: #fff; border-radius: 10px; padding: 20px; }
    .file-list h2 { color: #333; margin-bottom: 15px; border-bottom: 2px solid #4CAF50; padding-bottom: 10px; }
    .file-item {
      display: flex;
      justify-content: space-between;
      align-items: center;
      padding: 10px;
      border-bottom: 1px solid #eee;
    }
    .file-item:last-child { border-bottom: none; }
    .file-name { flex: 1; color: #333; word-break: break-all; }
    .file-size { color: #888; margin: 0 15px; min-width: 80px; text-align: right; }
    .file-actions { display: flex; gap: 8px; }
    .btn {
      padding: 6px 12px;
      border: none;
      border-radius: 4px;
      cursor: pointer;
      font-size: 12px;
      text-decoration: none;
      display: inline-block;
    }
    .btn-download { background: #2196F3; color: white; }
    .btn-delete { background: #f44336; color: white; }
    .btn:hover { opacity: 0.8; }
    
    .status { padding: 10px; margin: 10px 0; border-radius: 5px; display: none; }
    .status.success { background: #d4edda; color: #155724; display: block; }
    .status.error { background: #f8d7da; color: #721c24; display: block; }
    
    .info { background: #fff3cd; color: #856404; padding: 15px; border-radius: 5px; margin-bottom: 20px; }
  </style>
</head>
<body>
  <div class="container">
    <h1>📁 FYSETC SD WiFi File Manager</h1>
    
    <div class="info">
      <strong>How to use:</strong> Simply drag and drop G-code files (.gcode, .gco, .g) here to upload them to the SD card.
    </div>
    
    <div id="dropZone" class="upload-zone">
      <p><strong>Drag & Drop files here</strong></p>
      <p>or click to select files</p>
      <input type="file" id="fileInput" multiple style="display:none;">
    </div>
    
    <div id="status" class="status"></div>
    
    <div class="file-list">
      <h2>Files on SD Card</h2>
      <div id="fileList">Loading...</div>
    </div>
  </div>
  
  <script>
    const dropZone = document.getElementById('dropZone');
    const fileInput = document.getElementById('fileInput');
    const status = document.getElementById('status');
    const fileListDiv = document.getElementById('fileList');
    
    // Click to upload
    dropZone.addEventListener('click', () => fileInput.click());
    fileInput.addEventListener('change', handleFiles);
    
    // Drag and drop
    ['dragenter', 'dragover', 'dragleave', 'drop'].forEach(eventName => {
      dropZone.addEventListener(eventName, preventDefaults, false);
    });
    
    function preventDefaults(e) { e.preventDefault(); e.stopPropagation(); }
    
    ['dragenter', 'dragover'].forEach(eventName => {
      dropZone.addEventListener(eventName, () => dropZone.classList.add('dragover'), false);
    });
    
    ['dragleave', 'drop'].forEach(eventName => {
      dropZone.addEventListener(eventName, () => dropZone.classList.remove('dragover'), false);
    });
    
    dropZone.addEventListener('drop', handleDrop, false);
    
    function handleDrop(e) {
      const dt = e.dataTransfer;
      const files = dt.files;
      handleFiles({ target: { files: files } });
    }
    
    async function handleFiles(e) {
      const files = e.target.files;
      if (!files.length) return;
      
      for (let file of files) {
        await uploadFile(file);
      }
      loadFileList();
    }
    
    async function uploadFile(file) {
      status.className = 'status';
      status.textContent = 'Uploading ' + file.name + '...';
      
      const formData = new FormData();
      formData.append('file', file);
      
      try {
        const response = await fetch('/upload', {
          method: 'POST',
          body: formData
        });
        
        if (response.ok) {
          status.className = 'status success';
          status.textContent = '✓ ' + file.name + ' uploaded successfully!';
        } else {
          status.className = 'status error';
          status.textContent = '✗ Failed to upload ' + file.name;
        }
      } catch (error) {
        status.className = 'status error';
        status.textContent = '✗ Error: ' + error.message;
      }
      
      setTimeout(() => { status.className = 'status'; status.textContent = ''; }, 3000);
    }
    
    async function loadFileList() {
      try {
        const response = await fetch('/list');
        const data = await response.json();
        
        if (data.files && data.files.length > 0) {
          let html = '';
          data.files.forEach(file => {
            const size = formatSize(file.size);
            html += '<div class="file-item">';
            html += '<span class="file-name">' + escapeHtml(file.name) + '</span>';
            html += '<span class="file-size">' + size + '</span>';
            html += '<div class="file-actions">';
            html += '<a href="/download?file=' + encodeURIComponent(file.name) + '" class="btn btn-download">⬇ Download</a>';
            html += '<button onclick="deleteFile(\'' + escapeHtml(file.name) + '\')" class="btn btn-delete">🗑 Delete</button>';
            html += '</div></div>';
          });
          fileListDiv.innerHTML = html;
        } else {
          fileListDiv.innerHTML = '<p style="color:#888;">No files found on SD card</p>';
        }
      } catch (error) {
        fileListDiv.innerHTML = '<p style="color:red;">Error loading files</p>';
      }
    }
    
    async function deleteFile(filename) {
      if (!confirm('Delete ' + filename + '?')) return;
      
      try {
        const response = await fetch('/delete?file=' + encodeURIComponent(filename), { method: 'DELETE' });
        if (response.ok) {
          loadFileList();
          status.className = 'status success';
          status.textContent = '✓ ' + filename + ' deleted!';
          setTimeout(() => { status.className = 'status'; status.textContent = ''; }, 3000);
        }
      } catch (error) {
        status.className = 'status error';
        status.textContent = '✗ Failed to delete file';
      }
    }
    
    function formatSize(bytes) {
      if (bytes === 0) return '0 B';
      const k = 1024;
      const sizes = ['B', 'KB', 'MB', 'GB'];
      const i = Math.floor(Math.log(bytes) / Math.log(k));
      return parseFloat((bytes / Math.pow(k, i)).toFixed(1)) + ' ' + sizes[i];
    }
    
    function escapeHtml(text) {
      const div = document.createElement('div');
      div.textContent = text;
      return div.innerHTML;
    }
    
    // Load files on page load
    loadFileList();
  </script>
</body>
</html>
)rawliteral";

// ------------------------
void setup() {
// ------------------------
  Serial.begin(115200);
  delay(100);
  
  // LED indicator
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH); // LED off
  
  Serial.println("\n\nFYSETC SD WiFi - Simple File Server");
  Serial.println("====================================");
  
  // Initialize SD card
  Serial.print("Initializing SD card... ");
  if (!sd.begin(SD_CS, SPI_FULL_SPEED)) {
    Serial.println("FAILED!");
    errorBlink();
    return;
  }
  Serial.println("OK");
  
  // Load config from SD card
  loadConfig();
  
  // Connect to WiFi
  Serial.print("Connecting to WiFi (");
  Serial.print(wifiSSID);
  Serial.println(")...");
  
  WiFi.mode(WIFI_STA);
  WiFi.begin(wifiSSID, wifiPASS);
  
  int timeout = 0;
  while (WiFi.status() != WL_CONNECTED && timeout < 60) {
    delay(500);
    Serial.print(".");
    timeout++;
  }
  
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi connected!");
    Serial.print("IP address: ");
    Serial.println(WiFi.localIP());
    Serial.println("\nOpen http://" + WiFi.localIP().toString() + " in your browser");
    
    digitalWrite(LED_PIN, LOW); // LED on
    
    // Setup web server routes
    server.on("/", HTTP_GET, handleRoot);
    server.on("/list", HTTP_GET, handleList);
    server.on("/upload", HTTP_POST, []() { handleUpload(); });
    server.on("/download", HTTP_GET, handleDownload);
    server.on("/delete", HTTP_DELETE, handleDelete);
    server.onNotFound(handleNotFound);

    server.begin();
    Serial.println("HTTP server started on port " + String(HTTP_PORT));
  } else {
    Serial.println("\nWiFi connection failed!");
    Serial.println("Check your SETUP.INI file on the SD card");
    errorBlink();
  }
}

// ------------------------
void loop() {
// ------------------------
  server.handleClient();
  yield();
}

// ------------------------
bool loadConfig() {
// ------------------------
  // Try to load SETUP.INI from SD card
  // Format expected:
  // [WIFI]
  // SSID=your_network
  // PASSWORD=your_password
  
  SdFile iniFile;
  if (!iniFile.open("SETUP.INI", O_READ)) {
    Serial.println("SETUP.INI not found, using defaults");
    return false;
  }
  
  char line[128];
  bool inWifiSection = false;
  
  while (iniFile.available()) {
    int len = iniFile.fgets(line, sizeof(line));
    if (len <= 0) break;
    
    // Remove newline
    line[strcspn(line, "\r\n")] = 0;
    
    // Check for section
    if (strcmp(line, "[WIFI]") == 0) {
      inWifiSection = true;
      continue;
    }
    
    if (inWifiSection) {
      if (strncmp(line, "SSID=", 5) == 0) {
        strncpy(wifiSSID, line + 5, sizeof(wifiSSID) - 1);
        wifiSSID[sizeof(wifiSSID) - 1] = 0;
        Serial.print("Loaded SSID: ");
        Serial.println(wifiSSID);
      }
      else if (strncmp(line, "PASSWORD=", 9) == 0) {
        strncpy(wifiPASS, line + 9, sizeof(wifiPASS) - 1);
        wifiPASS[sizeof(wifiPASS) - 1] = 0;
        Serial.println("Loaded PASSWORD: ****");
      }
    }
  }
  
  iniFile.close();
  return true;
}

// ------------------------
void handleRoot() {
// ------------------------
  server.send(200, "text/html", INDEX_HTML);
}

// ------------------------
void handleList() {
// ------------------------
  SdFile root;
  if (!root.open("/", O_READ)) {
    server.send(500, "application/json", "{\"error\":\"Failed to open root directory\"}");
    return;
  }
  
  String json = "{\"files\":[";
  bool first = true;
  
  SdFile file;
  while (file.openNext(&root, O_READ)) {
    char name[256];
    file.getName(name, sizeof(name));
    
    // Skip hidden files and directories
    if (name[0] == '.' || file.isDir()) {
      file.close();
      continue;
    }
    
    if (!first) json += ",";
    first = false;
    
    json += "{\"name\":\"" + String(name) + "\",\"size\":" + String(file.fileSize()) + "}";
    file.close();
  }
  
  json += "]}";
  root.close();
  
  server.send(200, "application/json", json);
}

// ------------------------
void handleUpload() {
// ------------------------
  HTTPUpload& upload = server.upload();
  
  static SdFile* sdFile = nullptr;
  static String filename = "";
  
  if (upload.status == UPLOAD_FILE_START) {
    // Get filename from URL parameters or Content-Disposition
    String params = server.argName(0);
    if (server.hasArg("filename")) {
      filename = server.arg("filename");
    } else {
      // Try to extract from upload name
      filename = upload.filename;
    }
    
    if (filename.length() == 0) {
      server.send(400, "text/plain", "No filename provided");
      return;
    }
    
    // Remove path components for security
    int lastSlash = filename.lastIndexOf('/');
    if (lastSlash >= 0) {
      filename = filename.substring(lastSlash + 1);
    }
    lastSlash = filename.lastIndexOf('\\');
    if (lastSlash >= 0) {
      filename = filename.substring(lastSlash + 1);
    }
    
    Serial.print("Uploading: ");
    Serial.println(filename);
    
    // Create file on SD card
    sdFile = new SdFile();
    if (!sdFile->open(filename.c_str(), O_CREAT | O_WRITE | O_TRUNC)) {
      sdFile->close();
      delete sdFile;
      sdFile = nullptr;
      server.send(500, "text/plain", "Failed to create file on SD");
      return;
    }
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (sdFile != nullptr && upload.buf != nullptr && upload.currentSize > 0) {
      if (sdFile->write(upload.buf, upload.currentSize) != upload.currentSize) {
        sdFile->close();
        delete sdFile;
        sdFile = nullptr;
        sd.remove(filename.c_str());
        server.send(500, "text/plain", "Write failed");
        return;
      }
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (sdFile != nullptr) {
      sdFile->close();
      delete sdFile;
      sdFile = nullptr;
    }
    server.send(200, "text/plain", "Upload successful");
    Serial.print("Uploaded: ");
    Serial.print(filename);
    Serial.print(" (");
    Serial.print(upload.totalSize);
    Serial.println(" bytes)");
    filename = "";
    return;
  }
}

// ------------------------
void handleDownload() {
// ------------------------
  String filename = server.arg("file");
  if (filename.length() == 0) {
    server.send(400, "text/plain", "No filename specified");
    return;
  }
  
  SdFile dFile;
  if (!dFile.open(filename.c_str(), O_READ)) {
    server.send(404, "text/plain", "File not found");
    return;
  }
  
  String contentType = getMimeType(filename);
  server.setContentLength(dFile.fileSize());
  server.send(200, contentType, "");
  
  uint8_t buffer[512];
  int bytesRead;
  while ((bytesRead = dFile.read(buffer, sizeof(buffer))) > 0) {
    server.client().write(buffer, bytesRead);
    yield();
  }
  
  dFile.close();
}

// ------------------------
void handleDelete() {
// ------------------------
  String filename = server.arg("file");
  if (filename.length() == 0) {
    server.send(400, "text/plain", "No filename specified");
    return;
  }
  
  if (sd.remove(filename.c_str())) {
    server.send(200, "text/plain", "Deleted");
    Serial.print("Deleted: ");
    Serial.println(filename);
  } else {
    server.send(500, "text/plain", "Delete failed");
  }
}

// ------------------------
void handleNotFound() {
// ------------------------
  server.send(404, "text/plain", "Not Found");
}

// ------------------------
String getMimeType(String path) {
// ------------------------
  if (path.endsWith(".html")) return "text/html";
  if (path.endsWith(".css")) return "text/css";
  if (path.endsWith(".js")) return "application/javascript";
  if (path.endsWith(".json")) return "application/json";
  if (path.endsWith(".png")) return "image/png";
  if (path.endsWith(".jpg") || path.endsWith(".jpeg")) return "image/jpeg";
  if (path.endsWith(".gif")) return "image/gif";
  if (path.endsWith(".svg")) return "image/svg+xml";
  if (path.endsWith(".ico")) return "image/x-icon";
  if (path.endsWith(".txt")) return "text/plain";
  if (path.endsWith(".gcode") || path.endsWith(".gco") || path.endsWith(".g")) return "text/plain";
  if (path.endsWith(".stl")) return "application/sla";
  return "application/octet-stream";
}

// ------------------------
String urlDecode(const String& text) {
// ------------------------
  String decoded = "";
  char temp[] = "0x00";
  unsigned int len = text.length();
  unsigned int i = 0;
  while (i < len) {
    char decodedChar;
    char encodedChar = text.charAt(i++);
    if ((encodedChar == '%') && (i + 1 < len)) {
      temp[2] = text.charAt(i++);
      temp[3] = text.charAt(i++);
      decodedChar = strtol(temp, NULL, 16);
    } else {
      if (encodedChar == '+')
        decodedChar = ' ';
      else
        decodedChar = encodedChar;
    }
    decoded += decodedChar;
  }
  return decoded;
}

// ------------------------
void errorBlink() {
// ------------------------
  while (true) {
    digitalWrite(LED_PIN, LOW);
    delay(100);
    digitalWrite(LED_PIN, HIGH);
    delay(400);
  }
}
