/*
   Atom DTU LoRaWAN OTAA example. Enable TX to send one test uplink at startup
   and then listen for downlinks.

   Install M5-LoRaWAN, M5Atom and FastLED before compiling.
*/

#include <atomic>
#include "M5Atom.h"
#include "M5_LoRaWAN.h"

// Check local channel, antenna, power and airtime limits before enabling TX.
// Check module auto-join separately. This switch only controls the sketch.
constexpr bool kEnableTx = false;

// Match the RX2 frequency and channel mask to the DTU and network.
// The RX2 frequency is for downlinks only.
// K062 (CN470)     505300000 Hz   0400
// K063 (EU868)     869525000 Hz   0001  (default)
// K061 (US915)     923300000 Hz   0001
constexpr char kRx2Hz[]       = "869525000";
constexpr char kChannelMask[] = "0001";

// Enter your own OTAA credentials in hexadecimal.
constexpr char kDevEui[] = "";  // 16 hex digits
constexpr char kAppEui[] = "";  // 16 hex digits
constexpr char kAppKey[] = "";  // 32 hex digits

M5_LoRaWAN LoRaWAN;
bool radioReady = false;

typedef enum { kError = 0, kConnecting, kListening, kSending } DTUState_t;

std::atomic<DTUState_t> State{kConnecting};

void TaskLED(void *pvParameters) {
    while (1) {
        switch (State.load()) {
            case kError:
                M5.dis.drawpix(0, 0x00ff00);
                break;
            case kConnecting:
                M5.dis.drawpix(0, 0xff0000);
                break;
            case kListening:
                M5.dis.drawpix(0, 0x0000ff);
                break;
            case kSending:
                M5.dis.drawpix(0, 0xff000ff);
                break;
        }
        for (int i = 100; i > 0; i--) {
            M5.dis.setBrightness(i);
            FastLED.show();
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        for (int i = 0; i < 100; i++) {
            M5.dis.setBrightness(i);
            FastLED.show();
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
}

bool validHex(const char* value, size_t length) {
    return strlen(value) == length && strspn(value, "0123456789ABCDEFabcdef") == length;
}

bool configAccepted(int expectedReplies) {
    String reply = LoRaWAN.waitMsg(1000);
    if (reply.indexOf("ERR") != -1) return false;

    reply.replace("\r", "");
    reply += "\n";
    int start = 0;
    for (int end = reply.indexOf('\n'); end >= 0; end = reply.indexOf('\n', start)) {
        if (reply.substring(start, end) == "OK") --expectedReplies;
        start = end + 1;
    }
    return expectedReplies == 0;
}

void setup() {
    M5.begin(true, true, true);
    if (!kEnableTx) {
        Serial.println("TX disabled. Check local limits before setting kEnableTx to true.");
        return;
    }
    if (!validHex(kDevEui, 16) || !validHex(kAppEui, 16) || !validHex(kAppKey, 32)) {
        Serial.println("Set valid OTAA credentials before enabling TX.");
        return;
    }

    LoRaWAN.Init(&Serial2, 19, 22);  // Atom DTU RX and TX pins
    xTaskCreatePinnedToCore(TaskLED, "TaskLED", 4096, NULL, 1, NULL, 0);
    delay(100);
    if (!LoRaWAN.checkDeviceConnect()) {
        Serial.println("LoRaWAN module unavailable. TX disabled.");
        State = kError;
        return;
    }

    LoRaWAN.writeCMD("AT+ILOGLVL=0\r\n");
    LoRaWAN.configOTAA(kDevEui, kAppEui, kAppKey, "2");
    // One log setting and five activation settings.
    if (!configAccepted(6)) {
        Serial.println("Activation settings rejected. TX disabled.");
        State = kError;
        return;
    }

    LoRaWAN.setClass("2");
    LoRaWAN.writeCMD("AT+CWORKMODE=2\r\n");
    LoRaWAN.setRxWindow(kRx2Hz);
    LoRaWAN.setFreqMask(kChannelMask);

    // Class, work mode, RX2 window and channel mask.
    if (!configAccepted(4)) {
        Serial.println("LoRaWAN configuration failed. TX disabled.");
        State = kError;
        return;
    }

    // Request one join with auto-join disabled.
    LoRaWAN.writeCMD("AT+CJOIN=1,0,10,1\r\n");
    String joinReply = LoRaWAN.waitMsg(15000);
    joinReply.replace("\r", "");
    joinReply = "\n" + joinReply + "\n";
    if (joinReply.indexOf("\n+CJOIN:OK\n") == -1 || joinReply.indexOf("ERR") != -1 ||
        joinReply.indexOf("+CJOIN:FAIL") != -1) {
        Serial.println("Join failed or timed out. Uplink skipped.");
        State = kError;
        return;
    }

    // One confirmed uplink containing the seven bytes of "M5STACK".
    State = kSending;
    LoRaWAN.writeCMD("AT+DTRX=1,1,7,4D35535441434B\r\n");
    radioReady = true;
}

void loop() {
    if (!radioReady) {
        delay(1000);
        return;
    }

    String response = LoRaWAN.receiveMsg();
    State = kListening;
    if (response != "") {
        Serial.println("Received: ");
        Serial.println(response);
    }
}
