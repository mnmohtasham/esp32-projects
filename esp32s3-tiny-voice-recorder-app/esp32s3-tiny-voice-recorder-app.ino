#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <FS.h>
#include <ESP_I2S.h> // Modern ESP32 Core v3.x I2S Library
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>

// --- PIN DEFINITIONS ---
#define SD_CS      21
#define SD_SCK     7
#define SD_MISO    8
#define SD_MOSI    9

#define I2S_WS     42 // PDM Clock
#define I2S_SD     41 // PDM Data

// --- AUDIO SETTINGS ---
#define SAMPLE_RATE         16000  // Stable 16kHz Mono (Standard Speech Quality)
#define CHUNK_SIZE          1024   // Bytes per chunk
#define QUEUE_CHUNKS        32     // 32 chunks * 1024 = 32KB Memory Buffer

// Instantiating the new I2S Class for Core v3.x
I2SClass I2S;

// Global Variables
File audioFile;
uint32_t dataSize = 0;
bool isRecording = false;

// FreeRTOS Queue for Dual-Core communication
QueueHandle_t audioQueue;

// Function Prototypes
void startRecording();
void stopRecording();
void writeWavHeader(File& file, uint32_t pcmDataSize);
void micTask(void *pvParameters);
void sdWriteTask(void *pvParameters);

void setup() {
  Serial.begin(115200);

  // 1. Initialize SD Card
  SPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  if (!SD.begin(SD_CS)) {
    Serial.println("❌ SD Card Mount Failed!");
    while (1); 
  }
  Serial.println("✅ SD Card Mounted successfully.");

  // 2. Initialize PDM Mic using the new ESP32 Core v3.x API
  I2S.setPinsPdmRx(I2S_WS, I2S_SD); // Set Clock 42, Data 41
  if (!I2S.begin(I2S_MODE_PDM_RX, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
    Serial.println("❌ Failed to initialize I2S PDM RX!");
    while (1);
  }
  Serial.println("✅ I2S PDM RX Initialized successfully.");

  // 3. Create the FreeRTOS Memory Queue
  audioQueue = xQueueCreate(QUEUE_CHUNKS, CHUNK_SIZE);
  if (audioQueue == NULL) {
    Serial.println("❌ Failed to create memory queue!");
    while(1);
  }

  // 4. Launch Dual-Core Tasks
  // Core 0: Reads Microphone at highest priority
  xTaskCreatePinnedToCore(micTask, "MicTask", 8192, NULL, 2, NULL, 0); 
  
  // Core 1: Writes to SD Card in the background
  xTaskCreatePinnedToCore(sdWriteTask, "SDTask", 8192, NULL, 1, NULL, 1);
  
  Serial.println("\n✅ SYSTEM READY - DUAL CORE MODE (v3.x)");
  Serial.println("Type 'start' to begin recording.");
  Serial.println("Type 'stop' to end recording and save.");
}

// MAIN LOOP (Runs on Core 1, handles Serial commands)
void loop() {
  if (Serial.available() > 0) {
    String command = Serial.readStringUntil('\n');
    command.trim();

    if (command.equalsIgnoreCase("start")) {
      if (!isRecording) startRecording();
      else Serial.println("Already recording!");
    } 
    else if (command.equalsIgnoreCase("stop")) {
      if (isRecording) stopRecording();
      else Serial.println("Not recording right now.");
    }
  }
  vTaskDelay(pdMS_TO_TICKS(50)); 
}

// --- CORE 0 TASK: MICROPHONE READER ---
void micTask(void *pvParameters) {
  uint8_t buffer[CHUNK_SIZE];
  
  while (1) {
    if (isRecording) {
      // Use the new non-blocking Core v3.x readBytes method
      size_t bytesRead = I2S.readBytes((char*)buffer, CHUNK_SIZE);
      
      if (bytesRead > 0) {
        // Send data to the Memory Queue
        if (xQueueSend(audioQueue, buffer, 0) != pdTRUE) {
          Serial.println("⚠️ Warning: SD Card too slow! Memory queue is full.");
        }
      } else {
        Serial.println("⚠️ Warning: No audio data from mic! (Squeeze/Check B2B Connection)");
        vTaskDelay(pdMS_TO_TICKS(100)); // Prevent console spam
      }
    } else {
      vTaskDelay(pdMS_TO_TICKS(20)); // Rest when not recording
    }
  }
}

// --- CORE 1 TASK: SD CARD WRITER ---
void sdWriteTask(void *pvParameters) {
  uint8_t buffer[CHUNK_SIZE];
  unsigned long lastFlushTime = 0;
  
  while (1) {
    if (isRecording) {
      // Wait for audio chunks from the memory queue
      if (xQueueReceive(audioQueue, buffer, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (audioFile) {
          audioFile.write(buffer, CHUNK_SIZE);
          dataSize += CHUNK_SIZE;
        }
      }

      // Auto-save the file safely every 3 seconds
      if (millis() - lastFlushTime > 3000) {
        if (audioFile) {
          writeWavHeader(audioFile, dataSize);
          audioFile.seek(44 + dataSize); // Move cursor back to the end to keep writing
          audioFile.flush(); 
        }
        lastFlushTime = millis();
      }
    } else {
      xQueueReset(audioQueue);
      vTaskDelay(pdMS_TO_TICKS(20));
    }
  }
}

// --- HELPER FUNCTIONS ---

void startRecording() {
  char filename[32];
  int fileNum = 1;
  while (true) {
    sprintf(filename, "/rec_%03d.wav", fileNum);
    if (!SD.exists(filename)) break;
    fileNum++;
  }
  
  audioFile = SD.open(filename, FILE_WRITE);
  if (!audioFile) {
    Serial.println("❌ Failed to create file on SD Card!");
    return;
  }
  
  uint8_t dummyHeader[44] = {0};
  audioFile.write(dummyHeader, 44);
  
  dataSize = 0;
  xQueueReset(audioQueue); 
  isRecording = true;
  
  Serial.print("▶️ Started recording to: ");
  Serial.println(filename);
}

void stopRecording() {
  isRecording = false; // Tells Core 0 and Core 1 to stop
  
  vTaskDelay(pdMS_TO_TICKS(150)); // Allow final buffer write
  
  if (audioFile) {
    writeWavHeader(audioFile, dataSize);
    audioFile.close();
    Serial.println("⏹️ Recording stopped and safely saved!");
  }
}

void writeWavHeader(File& file, uint32_t pcmDataSize) {
  uint32_t sampleRate = SAMPLE_RATE;
  uint16_t numChannels = 1;
  uint16_t bitsPerSample = 16;
  uint32_t byteRate = sampleRate * numChannels * (bitsPerSample / 8);
  uint32_t chunkSize = 36 + pcmDataSize;
  
  uint8_t header[44];
  header[0] = 'R'; header[1] = 'I'; header[2] = 'F'; header[3] = 'F';
  header[4] = chunkSize & 0xFF; header[5] = (chunkSize >> 8) & 0xFF; header[6] = (chunkSize >> 16) & 0xFF; header[7] = (chunkSize >> 24) & 0xFF;
  header[8] = 'W'; header[9] = 'A'; header[10] = 'V'; header[11] = 'E';
  header[12] = 'f'; header[13] = 'm'; header[14] = 't'; header[15] = ' ';
  header[16] = 16; header[17] = 0; header[18] = 0; header[19] = 0;
  header[20] = 1; header[21] = 0;
  header[22] = numChannels; header[23] = 0;
  header[24] = sampleRate & 0xFF; header[25] = (sampleRate >> 8) & 0xFF; header[26] = (sampleRate >> 16) & 0xFF; header[27] = (sampleRate >> 24) & 0xFF;
  header[28] = byteRate & 0xFF; header[29] = (byteRate >> 8) & 0xFF; header[30] = (byteRate >> 16) & 0xFF; header[31] = (byteRate >> 24) & 0xFF;
  header[32] = numChannels * (bitsPerSample / 8); header[33] = 0;
  header[34] = bitsPerSample; header[35] = 0;
  header[36] = 'd'; header[37] = 'a'; header[38] = 't'; header[39] = 'a';
  header[40] = pcmDataSize & 0xFF; header[41] = (pcmDataSize >> 8) & 0xFF; header[42] = (pcmDataSize >> 16) & 0xFF; header[43] = (pcmDataSize >> 24) & 0xFF;
  
  file.seek(0);
  file.write(header, 44);
}
