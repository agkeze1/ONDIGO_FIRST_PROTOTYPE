#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Keypad.h>
#include <SPI.h>
#include <MFRC522.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <WiFiManager.h>
#include <WiFiUdp.h>
#include <NTPClient.h>

#define SCREEN_WIDTH 128  // OLED display width, in pixels
#define SCREEN_HEIGHT 64  // OLED display height, in pixels
#define OLED_RESET    -1  // Reset pin # (or -1 if sharing Arduino reset pin)

#define BUZZER_PIN 15  // Buzzer pin 

// For MFRC522 RFID reader
#define SS_PIN 5
#define RST_PIN 17 
#define IS_PIN 2 // Identification Successful Pin
#define IF_PIN 4 // Identification Failed Pin

#define MOSFET_GPIO_PIN 16 // GPIO pin connected to the PNP MOSFET gate

// Global variable to store RFID UID
byte passengerUID[10]; 
byte passengerUIDSize = 0;
char passengerUIDString[30]; // String to store passenger card's UID in hex format
unsigned long lastRFIDReadTime = 0; // Variable to store the last RFID read time
const unsigned long RFID_RESET_INTERVAL = 60000; // Time interval to reset RFID reader (60 seconds)
const String driverId = "10"; // String to store driver's ID

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET); // Instantiate OLED 


// Keypad configuration for ESP32
const byte ROWS = 4;   // Four rows
const byte COLS = 4;   // Four columns
char keys[ROWS][COLS] = {
  {'1', '2', '3', 'A'},
  {'4', '5', '6', 'B'},
  {'7', '8', '9', 'C'},
  {'*', '0', '#', 'D'}
};

// Keypad GPIO pins for ESP32
byte rowPins[ROWS] = {13, 12, 14, 27};  // Connect to the row pinouts of the keypad
byte colPins[COLS] = {26, 25, 33, 32};  // Connect to the column pinouts of the keypad

Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);

// Timer variables to show Screensaver
unsigned long currentMillis = 0; // Check how much time has passed in
unsigned long previousMillis = 0; // Store the last time the function was called
const unsigned long interval = 300000; // 5 minutes in milliseconds (300,000 ms)

// Naira currency symbol image ( 18 * 14 px )
const uint8_t nairaSymbol[] PROGMEM = {
  0x00, 0x00, 0x00, 0x18, 0x0e, 0x00, 0x1c, 0x0e, 0x00, 0x1e, 0x0e, 0x00, 0x7f, 0xff, 0x80, 0x7f, 
  0xff, 0x80, 0x3f, 0xce, 0x00, 0x19, 0xee, 0x00, 0x7f, 0xff, 0x80, 0x7f, 0xff, 0x80, 0x3c, 0x3e, 
  0x00, 0x18, 0x1e, 0x00, 0x18, 0x0e, 0x00, 0x18, 0x06, 0x00
};

// Naira currency symbol image ( 9 * 7 px )
const uint8_t nairaSymbolSmall[] PROGMEM = {
  0x00, 0x00, 0x63, 0x00, 0x7f, 0x00, 0x7f, 0x00, 0x7f, 0x00, 0x67, 0x00, 0x42, 0x00
};

String amount = ""; // Fare / withdrawal amount 
String walletBalance = ""; // Driver's wallet balance
bool isFixedAmount = false; // true when fixd fare is selected
String pin = "";
int pinTryCount = 0; // Number of times PIN has been entered. This is targeted at Fare collection above #1,000
bool isScreensaverActive = false;
bool prevTransactionFailed = true; // To keep track if previous transaction failed
bool walletBalForWithdrawalAlreadyFetched = false; // True if wallet balance has previously been fetched during Fund withdrawal

enum Screen {SCREENSAVER, HOME, AMOUNT, WALLET_BALANCE, TAP_AND_PAY, PREV_TRANS_STATUS, PIN, MENU_HOME, MENU_FARE, FUND_WITHDRAWAL}; // Enum for device screens
Screen currentScreen = HOME; // Active Device Screen (HOME is default)

enum Action {WALLET_BALANCE_ACTION, WITHDRAWAL_ACTION, FARE_PAYMENT_ACTION}; // Enum to know the current Action that is being performed which requires entering of PIN
Action currentAction = FARE_PAYMENT_ACTION; 

// Menu Variables 
const int menuHomeMaxItemsPerPage = 3; // Max items to display at a time on Menu Home screen
const int menuFareMaxItemsPerPage = 2; // Max items to display at a time on Menu Fare screen
const int menuItemHeight = 12; // Height of each menu item
int currentItemIndex = 0; // Index of the currently selected item
int topItemIndex = 0; // Index of the topmost visible item

// Menu Home items
const char* menuHomeItems[] = {
  "1. COLLECT FARE", 
  "2. WALLET BALANCE", 
  "3. WITHDRAWAL", 
  "4. MESSAGES",
  "5. TEST CONNECTION", 
  "6. ADMIN", 
  "7. SETTINGS"
};
const int totalMenuHomeItems = sizeof(menuHomeItems) / sizeof(menuHomeItems[0]);

// Menu Fare items
const char* menuFareItems[] = {
  "1. FIXED FARE", 
  "2. VARIABLE FARE"
};
const int totalMenuFareItems = sizeof(menuFareItems) / sizeof(menuFareItems[0]);

MFRC522 rfid(SS_PIN, RST_PIN); 

const char* ssid = "eazymoney";
const char* password = "Waxymyrya@1@2";

WiFiManager wm; 
bool wiFiConnected; // For indicating if wiFi is connected or not

// For Key 'A' long press, so device can be powered off
static unsigned long keyAPressStartTime = 0;
static bool keyAStillPressed = false;
unsigned long lastUpdateTime = 0;
unsigned long lastMillis = 0;
const unsigned long timeInterval = 1000; // Interval to simulate each second

// Timezone configuration
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", 3600, 60000); 

// Arrays for day and month names
const char* daysOfTheWeek[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
const char* monthsOfTheYear[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

String serverEndpoint = "https://ondigo-ng.com"; // Global base URL
HTTPClient http; // Instantiate HTTPClient

void setup() {   
  pinMode(32, INPUT);
  pinMode(MOSFET_GPIO_PIN, OUTPUT);
  digitalWrite(MOSFET_GPIO_PIN, HIGH);  // Keep the P-CH MOSFET ON initially 

  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(IS_PIN, OUTPUT);
  pinMode(IF_PIN, OUTPUT);

  delay(500); // Delay to allow RFID reader to initialize

  Serial.begin(115200);

  SPI.begin(); // Init SPI bus
  rfid.PCD_Init(); // Init RC522 

  // timeClient.begin();  // Initialize NTP client

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {  // Address 0x3C or 0x3D for most 128x64 OLED displays
    Serial.println(F("SSD1306 allocation failed"));
    for (;;);
  }

  display.setTextColor(WHITE);
  displayTextScreen("Booting..."); // Display splash screen

  digitalWrite(BUZZER_PIN,HIGH);
  delay(200);
  digitalWrite(BUZZER_PIN,LOW);

  // WiFi.begin(ssid, password); // Connect to WiFi
  
  // // Wait for connection
  // while (WiFi.status() != WL_CONNECTED) {
  //   char key = keypad.getKey();  // Read keypad input 

  //   delay(1000);
  //   Serial.println("Connecting to WiFi...");

  //   executeShutdownAttempt();

  //   if(key && key == 'A') {
  //     keyAPressStartTime = millis();
  //     keyAStillPressed = true;
  //   }
  // }

  // Serial.println("Connected to WiFi");

  // WiFi configuration
  WiFi.mode(WIFI_STA); // Set WiFi mode to station
  // wm.resetSettings();
  connectToWiFi();

  // Configuring timer
  timeClient.begin();
  timeClient.update();
  lastUpdateTime = timeClient.getEpochTime();
  lastMillis = millis();

  http.setTimeout(15000); // Set Http timeout to 15 seconds

  displaySplashScreen(); // Display splash screen
  delay(2000);
  displayHomeScreen();
}

void loop() {   
  if(isScreensaverActive){
    processScreensaver();
  }
  // processScreensaver();

  // Reset the RFID reader if no card is read within the specified interval
  if (millis() - lastRFIDReadTime >= RFID_RESET_INTERVAL) {
    Serial.println("Resetting RFID reader...");
    resetRFID();
    lastRFIDReadTime = millis(); // Update the last RFID read time after reset
  }
  
  currentMillis = millis();

  if (currentMillis - previousMillis >= interval) {
    // If 5 minutes have passed, display screensaver
    isScreensaverActive = true;
    processScreensaver();    
  }

  if(currentScreen == TAP_AND_PAY && !isScreensaverActive){
    ReadRFID();
  }

  if (walletBalForWithdrawalAlreadyFetched && !isScreensaverActive) {
    displayWithdrawalScreen();
  }

  char key = keypad.getKey();  // Read keypad input 

  executeShutdownAttempt(); // Shutdown device if key 'A' is long-pressed
  
  if(key){
    if (key != 'A') { 
      if (isScreensaverActive) { // If screensaver is active 
        isScreensaverActive = false;// Disable screensaver      
        displayCurrentScreen(); // Display the current screen
      } else {
        // Normal key handling when screensaver is not active
        switch (currentScreen) {
          case HOME:
            handleHomeScreen(key);
            break;
          case AMOUNT:
            handleAmountScreen(key);
            break;
          case TAP_AND_PAY:
            handleTapAndPayScreen(key);
            break;
          case PIN:
            handlePinScreen(key);
            break;
          case MENU_HOME:
            handleMenuHomeScreen(key);
            break;
          case MENU_FARE:
            handleMenuFareScreen(key);
            break;
          case WALLET_BALANCE:
            handleWalletBalanceScreen(key);
            break;
          case PREV_TRANS_STATUS:
            handlePrevTransStatusScreen(key);
            break;
          case FUND_WITHDRAWAL:
            handleFundWithdrawalScreen(key);
            break;
        }
      }
    } else if (key == 'A') {  // Press 'A' to power off device or to toggle screensaver
      keyAPressStartTime = millis();
      keyAStillPressed = true;

      if (isScreensaverActive){
        isScreensaverActive = false;
        displayCurrentScreen();
      } else {
        isScreensaverActive = true;
        processScreensaver();
      }
    }
  }  
}

void connectToWiFi(){
  wiFiConnected = wm.autoConnect("ONDIGO-DEVICE","Password@1"); // Initial credential for WiFiManager

  if(!wiFiConnected) {
    Serial.println("Failed to connect WiFi!");
  } else {
    Serial.println("WiFi connected successfully!");
  }   
}

void processScreensaver() {
  unsigned long currentMillis = millis();
  
  // Check if 1 second has passed
  if (currentMillis - lastMillis >= timeInterval) {
    // Calculate the number of seconds that have passed
    unsigned long elapsedSeconds = (currentMillis - lastMillis) / 1000;
    lastUpdateTime += elapsedSeconds;  // Update lastUpdateTime with the actual elapsed seconds
    lastMillis = currentMillis;        // Reset lastMillis to currentMillis
  }

  // Calculate date and time based on lastUpdateTime
  unsigned long currentTime = lastUpdateTime;

  int currentYear = 1970 + (currentTime / 31556926);
  int currentMonth = (currentTime % 31556926) / 2629743;
  int currentDay = (currentTime % 2629743) / 86400;

  int dayOfTheWeek = (currentTime / 86400 + 4) % 7;
  int hour = (currentTime % 86400) / 3600;
  int minute = (currentTime % 3600) / 60;

  String daySuffix = getDaySuffix(currentDay);
  String formattedDate = String(daysOfTheWeek[dayOfTheWeek]) + ", " +
                         String(currentDay) + daySuffix + " " +
                         String(monthsOfTheYear[currentMonth]) + ". " +
                         String(currentYear);

  String formattedTime = formatTime(hour, minute);
  displayScreenSaverScreen(formattedDate, formattedTime);
}

String getDaySuffix(int day) {
  if (day == 1 || day == 21 || day == 31) return "st";
  if (day == 2 || day == 22) return "nd";
  if (day == 3 || day == 23) return "rd";
  return "th";
}

String formatTime(int hour, int minute) {
  String period = "AM";
  if (hour >= 12) {
    period = "PM";
    if (hour > 12) hour -= 12;
  }
  if (hour == 0) hour = 12;  // Midnight case

  char timeBuffer[6];
  sprintf(timeBuffer, "%02d:%02d", hour, minute);
  return String(timeBuffer) + period;
}

// RFID functions

void ReadRFID(){
// Reset the loop if no new card present on the sensor/reader or if the NUID has not been read. This saves the entire process when idle.
  if ( ! rfid.PICC_IsNewCardPresent() || ! rfid.PICC_ReadCardSerial())
    return;
  
  Serial.println("RFID Read");

  MFRC522::PICC_Type piccType = rfid.PICC_GetType(rfid.uid.sak); 
  
  digitalWrite(BUZZER_PIN, HIGH);
  delay(200);
  digitalWrite(BUZZER_PIN, LOW);

  Serial.print(F("RFID Tag UID:"));
  printHex(rfid.uid.uidByte, rfid.uid.size);
  Serial.println("");
 
  // Store the UID in the global variable
  passengerUIDSize = rfid.uid.size;
  for (byte i = 0; i < passengerUIDSize; i++) {
    passengerUID[i] = rfid.uid.uidByte[i];
  }

  // Convert the UID to a string
  uidToString(passengerUID, passengerUIDSize, passengerUIDString);

  rfid.PICC_HaltA(); // Halt PICC

  if(amount.toInt() >= 1000) {
    currentAction = FARE_PAYMENT_ACTION; 
    displayPinScreen();
  } else {
    makeFarePayment(); // Pay for fare with the read passenger's UID
  }

  lastRFIDReadTime = millis(); // Update the last RFID read time
  resetScreensaverTimer();
} 

void resetRFID() {
  // Reset and reinitialize the RFID reader
  rfid.PCD_Reset();
  delay(50); // Give some time for the reset to take effect
  rfid.PCD_Init();
  Serial.println("RFID reader reset successfully.");
}

//Routine to dump a byte array as hex values to Serial. 
void printHex(byte *buffer, byte bufferSize) {
  for (byte i = 0; i < bufferSize; i++) {
    Serial.print(buffer[i] < 0x10 ? " 0" : " ");
    Serial.print(buffer[i], HEX);
  }
}

// Function to convert the UID to a string without spaces and in lowercase
void uidToString(byte *uid, byte uidSize, char *uidString) {
  uidString[0] = '\0';  // Initialize the string
  for (byte i = 0; i < uidSize; i++) {
    char hex[3];
    sprintf(hex, "%02X", uid[i]);
    strcat(uidString, hex);
  }
  toLowerCase(uidString);  // Convert to lowercase
}

// Function to convert a string to lowercase
void toLowerCase(char *str) {
  for (int i = 0; str[i]; i++) {
    str[i] = tolower(str[i]);
  }
}

// Fetch driver's wallet balance
void getWalletBalance() {
  if (wiFiConnected) { // Check WiFi connection
    
    displayTextScreen("Fetching Balance...");
    
    String endpoint = serverEndpoint + "/getWalletBalance/" + driverId;
    http.begin(endpoint); // Start connection
    
    int httpResponseCode = http.GET(); // Make GET request

    String response = http.getString(); // Get the response as a string

    DynamicJsonDocument doc(1024); // Allocate a buffer for JSON parsing
    DeserializationError error = deserializeJson(doc, response);

    int code = doc["code"]; // Custom status code
    
    if (httpResponseCode == 200 || httpResponseCode == 201) { // Check for a successful response
      String response = http.getString(); // Get the response as a string

      if(!error) {
        int driverBalance = doc["driverBalance"]; // Extract driverBalance        
        walletBalance = String(driverBalance);

        displayWalletBalanceScreen(); 

        digitalWrite(BUZZER_PIN, HIGH);
        digitalWrite(IS_PIN, HIGH);
        delay(500);
        digitalWrite(IS_PIN, LOW);
        digitalWrite(BUZZER_PIN, LOW);
      } else {
        Serial.print("JSON Parsing failed: ");
        Serial.println(error.c_str());

        displayTextScreen("Failed!");
      }

    } else if (httpResponseCode >= 400) {

      switch (code) {
        case 1004:      
          displayTextScreen("Incorrect Pin!");
          break;
        case 1005:      
          displayTextScreen("Invalid Machine!");
          break;
        case 1007:      
          displayTextScreen("Driver not Found!");
          break;
      }

      failureAlert();
      
      displayHomeScreen();
    }    
    http.end(); // End the connection
  } else {
    Serial.println("WiFi Disconnected");
  }
}

// Pay Fare
void makeFarePayment() {
  if (wiFiConnected) { // Check WiFi connection

    displayTextScreen("Processing...");
    
    String endpoint = serverEndpoint + "/payFare";
    http.begin(endpoint); // Start connection

    // Set content type to application/json
    http.addHeader("Content-Type", "application/json");

    // JSON payload
    String postData = "{\"amount\":" + String(amount.toInt()) + 
                  ", \"passengerUID\":\"" + passengerUIDString + 
                  "\", \"passengerPin\":\"" + pin + 
                  "\", \"driverId\":\"" + driverId + "\"}";
    
    int httpResponseCode = http.POST(postData); // Make POST request
    
    String response = http.getString(); // Get the response as a string

    DynamicJsonDocument doc(1024); // Allocate a buffer for JSON parsing
    DeserializationError error = deserializeJson(doc, response);

    int code = doc["code"]; // Custom status code

    // Serial.print("JSON Parsing failed: ");
    // Serial.println(error.c_str());

    // displayTextScreen("Failed!");

    if (httpResponseCode == 200 || httpResponseCode == 201) { // Checking for a successful response

      displayTextScreen("Successful!");  

      successAlert();

      prevTransactionFailed = false;

      nextScreenAfterFarePayment(); 

    } else if (httpResponseCode >= 400) {
      
      if(code == 1004 && pinTryCount < 3) { // Incorrect PIN (Retry PIN 2 more times)
        displayTextScreen("Incorrect Pin!");
        pinTryCount++;
        failureAlert();
        displayRetryPin();
        currentScreen = PIN;
      } else {
          switch (code) {
            case 1002:      
              displayTextScreen("Invalid Card!");
              break;
            case 1003:      
              displayTextScreen("Card Blocked!");
              break;
            case 1005:      
              displayTextScreen("Invalid Machine!");
              break;
            case 1006:      
              displayTextScreen("Insufficient fund!");
              break;
          }

        failureAlert();
        nextScreenAfterFarePayment();
      }
      
      prevTransactionFailed = true;
    } 
    Serial.println(response); // Remove this
    pin = ""; // Clear PIN
    http.end(); // End the connection
  } else {
    prevTransactionFailed = true;
    Serial.println("WiFi Disconnected");
  }

  resetScreensaverTimer();
}

// Fund withdrawal by driver
void fundWithdrawal() {
  if (wiFiConnected) { // Check WiFi connection

    displayTextScreen("Processing...");
    
    String endpoint = serverEndpoint + "/fundWithdrawal";

    http.begin(endpoint); // Start connection

    // Set content type to application/json
    http.addHeader("Content-Type", "application/json");

    // JSON payload
    String postData = "{\"amount\":" + String(amount.toInt()) + 
                 ", \"driverPin\":" + String(pin.toInt()) + 
                 ", \"driverId\":" + driverId + "}";

    
    int httpResponseCode = http.POST(postData); // Make POST request
    
    String response = http.getString(); // Get the response as a string

    DynamicJsonDocument doc(1024); // Allocate a buffer for JSON parsing
    DeserializationError error = deserializeJson(doc, response);

    int code = doc["code"]; // Custom status code

    switch (code) {
      case 1001:
        displayTextScreen("Successful!");  

        digitalWrite(IS_PIN, HIGH);
        digitalWrite(BUZZER_PIN, HIGH);
        delay(1500);
        digitalWrite(IS_PIN, LOW);
        digitalWrite(BUZZER_PIN, LOW);

        displayHomeScreen(); 
        break;
      case 1004:      
        onWithdrawalFailure("Incorrect PIN!"); 
        break;
      case 1005:    
        onWithdrawalFailure("Machine not found!"); 
        break;
      case 1006:      
        onWithdrawalFailure("Insufficient fund!"); 
        break;
      case 1007:      
        onWithdrawalFailure("Driver not found!"); 
        break;
    }    

    http.end(); // End the connection
  } else {
    Serial.println("WiFi Disconnected");
    displayHomeScreen();
  }
}

void onWithdrawalFailure(String failureText){
  displayTextScreen(failureText);
  failureAlert();
  displayHomeScreen();
}

// Handler functions

void handleHomeScreen(char key) {
  if(key == '*' || key == '#') return;

  if (key == 'B' || key == 'C' || key == 'D') {
    currentScreen = MENU_HOME;
    displayMenuHome();
  } else if (key == '0') {
    currentScreen = PREV_TRANS_STATUS;
    displayLastTransactionStatus();
  } else {
    currentScreen = AMOUNT;
    handleAmountScreen(key);
  }
}

void handleAmountScreen(char key) {
  if (key >= '0' && key <= '9' && amount.length() < 5) {
    amount += key;  // Append the entered number to the amount
    displayEnterAmountScreen();  // Update display
  } else if (key == '*' && amount.length() > 0) {
    // Clear amount
    amount = "";
    displayEnterAmountScreen();  // Update display
  } else if (key == '#' && amount.length() > 0) {
    // Remove last character from the amount
    amount.remove(amount.length() - 1);
    displayEnterAmountScreen();
  } else if (key == '#' && amount.length() == 0) {
    // Go back to Enter amount and tap to pay screen
    displayHomeScreen();
  } else if (key == 'D' && amount.length() > 0) {
    // Tap to pay amount screen
    currentScreen = TAP_AND_PAY;
    displayTapAndPayAmountScreen();
  } 
}

void handlePinScreen(char key) {
  if (key >= '0' && key <= '9' && pin.length() < 4) {
    pin += key;  // Append the entered number to pin variable
    displayPinScreen();  // Update display
  } else if (key == '*' && pin.length() > 0) {
    // Clear PIN
    pin = "";
    displayPinScreen();  // Update display
  } else if (key == '#' && pin.length() > 0) {
    // Remove last character from PIN
    pin.remove(pin.length() - 1);
    displayPinScreen();  // Update display
  } else if (key == '#' && pin.length() == 0) {
    // Go back to tap and pay amount screen
    displayHomeScreen();
  } else if (key == 'D' && pin.length() == 4) {
    // Process fare payment if pin is correct
    switch(currentAction) {
      case WALLET_BALANCE_ACTION: 
        if(PINIsValid()){          
          getWalletBalance();
        } else {
          displayPinScreen();
        } 
        break;
      case WITHDRAWAL_ACTION: 
        // Call endpoint to validate entered PIN
        if(PINIsValid()){          
          displayTextScreen("Fetching Balance...");
          displayWithdrawalScreen();
        } else {
          displayPinScreen();
        }     
        break;
      case FARE_PAYMENT_ACTION: 
        makeFarePayment();
        break;
    }
  } 
}

// Call the endpoint to validate PIN
bool PINIsValid(){
  if(pin.length() < 4) {
    return false;
  }
  if(pin == "4308") { // If pin is valid
    digitalWrite(IS_PIN, HIGH);
    digitalWrite(BUZZER_PIN, HIGH);
    delay(500);
    digitalWrite(IS_PIN, LOW);
    digitalWrite(BUZZER_PIN, LOW);
    return true;
  } else {
    displayTextScreen("Incorrect PIN");
    delay(1000);
    pin = ""; // Clear PIN
    return false;
  }
}

void handleTapAndPayScreen(char key) {
  if (key == '#') {
    currentScreen = AMOUNT;
    // Go back to Enter amount and tap to pay screen
    displayHomeScreen();
  } else if (key == '0') {
    displayLastTransactionStatus();
  }
}

void handlePrevTransStatusScreen(char key) {
  if(key != '#') return;

  if(isFixedAmount && amount.length() > 0) {
    currentScreen = TAP_AND_PAY;    
    displayTapAndPayAmountScreen(); // Go back to Tap and Pay screen
  } else {
    currentScreen = HOME;    
    displayHomeScreen(); // Go back to Home screen
  }
}

void handleMenuHomeScreen(char key) { 
  if (key == 'B') {  
    scrollUp();
  } else if (key == 'C') { 
    scrollDown();
  } else if (key == '#') {
    displayHomeScreen();
  } else if (key == 'D') {
    switch(currentItemIndex){
      case 0:
        displayMenuFare();
        break;
      case 1:
        currentAction = WALLET_BALANCE_ACTION;
        pin = ""; // Reset PIN
        displayPinScreen();
        break;
      case 2:
        currentAction = WITHDRAWAL_ACTION;
        pin = ""; // Reset PIN
        walletBalance = ""; // Reset Wallet balance
        displayPinScreen();
        break;
    }
    resetMenuItemIndex();
  } else {    
    displayMenuHome(); 
  }  
}

void handleMenuFareScreen(char key) { 
  if (key == 'B') { 
    scrollUp();
  } else if (key == 'C') { 
    scrollDown();
  } else if (key == '#') {
    resetMenuItemIndex();
    displayMenuHome();
  } else if (key == 'D') {
    switch(currentItemIndex){
      case 0:
        isFixedAmount = true;
        displayEnterAmountScreen();
        break;
      case 1:
        isFixedAmount = false;
        displayEnterAmountScreen();
        break;
    }
  } else {    
    displayMenuFare();
  }  
}

void handleWalletBalanceScreen(char key) {
  if(key == '#') {
    pin = ""; // Clear PIN
    displayHomeScreen();
  }
}

void handleFundWithdrawalScreen(char key) {
  if (key >= '0' && key <= '9' && amount.length() < 8) {
    String newAmount = amount + key;
    long comparableAmount = newAmount.toInt();
    long walletBalanceInt = walletBalance.toInt();

    if(comparableAmount <= walletBalanceInt) {
      amount += key;  // Append the entered number to the amount
      displayWithdrawalScreen();  // Update display
    }
  } else if (key == '*' && amount.length() > 0) {
    // Clear amount
    amount = "";
    displayWithdrawalScreen();  // Update display
  } else if (key == '#' && amount.length() > 0) {
    // Remove last character from the amount
    amount.remove(amount.length() - 1);
    displayWithdrawalScreen();
  } else if (key == '#' && amount.length() == 0) {
    walletBalForWithdrawalAlreadyFetched = false;
    displayHomeScreen(); // Go back to Enter amount and tap to pay screen
  } else if (key == 'D' && amount.length() > 0) {
    walletBalForWithdrawalAlreadyFetched = false;
    // currentScreen = FUND_WITHDRAWAL;
    fundWithdrawal();
  } 
}

// Alerts
void successAlert() {
  digitalWrite(IS_PIN, HIGH);
  digitalWrite(BUZZER_PIN, HIGH);
  delay(1000);
  digitalWrite(IS_PIN, LOW);
  digitalWrite(BUZZER_PIN, LOW);
}

void failureAlert() {
  digitalWrite(IF_PIN, HIGH);
  digitalWrite(BUZZER_PIN, HIGH);
  delay(200);
  digitalWrite(IF_PIN, LOW);
  digitalWrite(BUZZER_PIN, LOW);
  delay(200);
  digitalWrite(IF_PIN, HIGH);
  digitalWrite(BUZZER_PIN, HIGH);
  delay(200);
  digitalWrite(IF_PIN, LOW);
  digitalWrite(BUZZER_PIN, LOW);
  delay(200);
  digitalWrite(IF_PIN, HIGH);
  digitalWrite(BUZZER_PIN, HIGH);
  delay(200);
  digitalWrite(IF_PIN, LOW);
  digitalWrite(BUZZER_PIN, LOW);
}

// Displays 

void displayNetworkAndBatteryStatus() {
  // 10 * 8 px 
  const uint8_t netImage[] PROGMEM = {
   0x00, 0x80, 0x01, 0xc0, 0x07, 0xc0, 0x07, 0xc0, 0x1f, 0xc0, 0xff, 0xc0, 0xff, 0xc0, 0x7f, 0x80
  };

  // 14 * 8 px
  const uint8_t batImage[] PROGMEM = {
   0x00, 0x00, 0x7f, 0xf0, 0x7f, 0xf0, 0x7f, 0xf8, 0x7f, 0xf8, 0x7f, 0xf0, 0x7f, 0xf0, 0x00, 0x00
  };

  display.drawBitmap(1, 1, netImage, 10, 8, WHITE);
  display.drawBitmap(115, 1, batImage, 14, 8, WHITE);

  display.setTextSize(1);
  display.setCursor(15, 1);
  display.print("MTN-NG");
}

void displaySplashScreen(){
  char text[] = "ONDIGO";
  display.clearDisplay();
  display.setTextSize(2);
  display.setCursor((SCREEN_WIDTH - strlen(text)*6*2) / 2, SCREEN_HEIGHT/2-8);
  display.print(text);
  display.display();
}

void displayScreenSaverScreen(String date, String time) {
  // currentScreen = SCREENSAVER;
  display.clearDisplay();

  const int LOGO_WIDTH = 30;
  const int LOGO_HEIGHT = 22;

  displayNetworkAndBatteryStatus(); // function to display Network signal strength and Battery percentage

  const uint8_t ondigo_logo[] PROGMEM = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00, 0x07, 0xe6, 0x1f, 0x80, 
    0x1f, 0xf0, 0x3f, 0xe0, 0x3c, 0x78, 0x78, 0xf0, 0x38, 0x18, 0x60, 0x70, 0x70, 0x1c, 0xe0, 0x38, 
    0x70, 0x0c, 0xc0, 0x38, 0x70, 0x0c, 0xc0, 0x38, 0x70, 0x1c, 0xe0, 0x38, 0x30, 0x18, 0x60, 0x30, 
    0x3c, 0x78, 0x78, 0xf0, 0x1f, 0xf0, 0x3f, 0xe0, 0x0f, 0xe0, 0x1f, 0xc0, 0x00, 0x00, 0x00, 0x00, 
    0x38, 0x38, 0x00, 0x00, 0x3e, 0x78, 0x00, 0x00, 0x1f, 0xf8, 0x00, 0x00, 0x0f, 0xe0, 0x00, 0x00, 
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
  };

  display.drawBitmap((display.width() - LOGO_WIDTH) / 2, (display.height() - LOGO_HEIGHT) / 2 - 4, ondigo_logo, LOGO_WIDTH, LOGO_HEIGHT, WHITE);

  // char date[] = "Tue, 17th Aug 2024";  // Date  
  // char time[] = "10:20AM";  // Time

  // Calculate text width
  int textSize = 1;  // textSize = 1 for default font size
  int dateTextWidth = date.length() * 6 * textSize; // Width of date text in px
  int timeTextWidth = time.length() * 6 * textSize; // Width of time text in px

  // Calculate X position to center the text
  int dateXPos = (SCREEN_WIDTH - dateTextWidth) / 2;
  int timeXPos = (SCREEN_WIDTH - timeTextWidth) / 2;
  int dateYPos = 45;
  int timeYPos = 55; 

  display.setTextSize(textSize);
  display.setTextColor(WHITE);

  // Set cursor position and display the text
  display.setCursor(dateXPos, dateYPos);
  display.print(date);
  display.setCursor(timeXPos, timeYPos);
  display.print(time);

  display.display();
}

void displayHomeScreen() {
  currentScreen = HOME;

  char label1[] = "Enter Amount and";
  char label2[] = "tap to Pay";  

  amount = ""; // Empty amount

  display.clearDisplay();

  displayNetworkAndBatteryStatus();

  display.setCursor((SCREEN_WIDTH-strlen(label1)*6)/2, (SCREEN_HEIGHT)/2-6);
  display.print(label1);
  display.setCursor((SCREEN_WIDTH-strlen(label2)*6)/2, (SCREEN_HEIGHT)/2+4);
  display.print(label2);
  display.display(); 
  resetScreensaverTimer();
}

void displayTapAndPayAmountScreen() {
  currentScreen = TAP_AND_PAY;

  char label[] = "Tap to Pay";

  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor((SCREEN_WIDTH-strlen(label)*6)/2, 12);
  display.print(label);
  displayAmount();
  display.display();
  resetScreensaverTimer();
}

void displayEnterAmountScreen() {
  currentScreen = AMOUNT;
  String label = isFixedAmount ? "Enter Fixed Amount" : "Enter Amount";

  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor((SCREEN_WIDTH-label.length()*6)/2, 12);
  display.print(label);
  displayAmount();
  display.display();
  resetScreensaverTimer();
}

void displayAmount(){
  String formattedAmount = formatAmountWithComma(amount);
  int amountX = (SCREEN_WIDTH - formattedAmount.length()*12)/2;
  int amountY = (SCREEN_HEIGHT)/2-4;

  display.setTextSize(2);
  if(amount.length() > 0){
    display.drawBitmap(amountX - 10, amountY, nairaSymbol, 18, 14, WHITE); // Draw Naira currency symbol
  }
  display.setCursor(amountX + 10, amountY);
  display.print(formattedAmount);
}

void displayWithdrawalScreen() {
  currentScreen = FUND_WITHDRAWAL;
  String label = "Wallet Balance";
  String amountText = "Enter Amount";
  String fetchText = "Fetching...";

  // Formatting and placement for Wallet Balance
  String formattedWalletBalance = walletBalance.length() > 0 ? formatAmountWithComma(walletBalance) : "0";
  int balanceXPos = (SCREEN_WIDTH - formattedWalletBalance.length()*6)/2;
  int balanceYPos = 15;

  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor((SCREEN_WIDTH-label.length()*6)/2, 5);
  display.print(label);

  if (walletBalForWithdrawalAlreadyFetched) {

    // Display Wallet Balance
    display.drawBitmap(balanceXPos - 7, balanceYPos, nairaSymbolSmall, 9, 7, WHITE); // Draw Naira currency symbol
    display.setCursor(balanceXPos + 7, balanceYPos);
    display.print(formattedWalletBalance);
  } else {

    if (wiFiConnected) { // Check WiFi connection   
      String endpoint = serverEndpoint + "/getWalletBalance/" + driverId;
      http.begin(endpoint); // Start connection
      
      int httpResponseCode = http.GET(); // Make GET request
      
      if (httpResponseCode == 200 || httpResponseCode == 201) { // Check for a successful response
        String response = http.getString(); // Get the response as a string

        DynamicJsonDocument doc(1024); // Allocate a buffer for JSON parsing
        DeserializationError error = deserializeJson(doc, response);

        if(!error) {
          int driverBalance = doc["driverBalance"]; // Extract driverBalance        
          walletBalance = String(driverBalance);
          walletBalForWithdrawalAlreadyFetched = true;
        } else {
          Serial.print("JSON Parsing failed: ");
          Serial.println(error.c_str());

          displayTextScreen("Failed!");
        }
      } else {
        Serial.print("Error on HTTP request: ");
        Serial.println(httpResponseCode);
      }
      
      http.end(); // End the connection
    } else {
      Serial.println("WiFi Disconnected");
    }
  } 

  // Display "Enter Amount"
  display.setCursor((SCREEN_WIDTH-amountText.length()*6)/2, balanceYPos + 18);
  display.print(amountText);

  // Formatting and placement for Entered amount
  String formattedAmount = amount.length() > 0 ? formatAmountWithComma(amount) : "0";
  int amountXPos = amount.length() > 5 ? (SCREEN_WIDTH - formattedAmount.length()*6)/2 : (SCREEN_WIDTH - formattedAmount.length()*12)/2;

  if(amount.length() > 5) {
    display.setTextSize(1); 
    display.drawBitmap(amountXPos - 7, balanceYPos + 30, nairaSymbolSmall, 9, 7, WHITE); // Draw Naira currency symbol
    display.setCursor(amountXPos + 7, balanceYPos + 30);
  } else {
    display.setTextSize(2); 
    display.drawBitmap(amountXPos - 10, balanceYPos + 30, nairaSymbol, 18, 14, WHITE); // Draw Naira currency symbol
    display.setCursor(amountXPos + 10, balanceYPos + 30);
  }

  display.print(formattedAmount);

  display.display();
  resetScreensaverTimer();
}

void displayWalletBalanceScreen() {
  currentScreen = WALLET_BALANCE;
  String label = "Wallet Balance";

  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor((SCREEN_WIDTH-label.length()*6)/2, 12);
  display.print(label);

  String formattedAmount = walletBalance.length() > 0 ? formatAmountWithComma(walletBalance) : "0";
  int XPos = walletBalance.length() > 5 ? (SCREEN_WIDTH - formattedAmount.length()*6)/2 : (SCREEN_WIDTH - formattedAmount.length()*12)/2;
  int YPos = (SCREEN_HEIGHT)/2-4;

  if(walletBalance.length() > 5) {
    display.setTextSize(1); 
    display.drawBitmap(XPos - 10, YPos, nairaSymbolSmall, 9, 7, WHITE); // Draw Naira currency symbol
  } else {
    display.setTextSize(2); 
    display.drawBitmap(XPos - 10, YPos, nairaSymbol, 18, 14, WHITE); // Draw Naira currency symbol
  }
  display.setCursor(XPos + 10, YPos);
  display.print(formattedAmount);
  display.display();
  resetScreensaverTimer();
}

// Display any text at the center of screen
void displayTextScreen(String text){
  display.clearDisplay();
  display.setCursor((SCREEN_WIDTH-text.length()*6)/2, (SCREEN_HEIGHT)/2-4);
  display.setTextSize(1);
  display.print(text);
  display.display();
  resetScreensaverTimer();
}

void displayLastTransactionStatus(){
  currentScreen = PREV_TRANS_STATUS;

  String failureText = "Trans. Failed!";
  String successText = "Trans. Succeeded!";

  display.clearDisplay();
  display.setTextSize(1);

  if (prevTransactionFailed) {
    display.setCursor((SCREEN_WIDTH-failureText.length()*6)/2, (SCREEN_HEIGHT)/2-4);
    display.print(failureText);
  } else {
    display.setCursor((SCREEN_WIDTH-successText.length()*6)/2, (SCREEN_HEIGHT)/2-4);
    display.print(successText);
  }
  display.display();
  resetScreensaverTimer();
}

void displayPinScreen(){
  currentScreen = PIN;
  char text[] = "Enter Pin";
  
  display.clearDisplay();
  display.setCursor((SCREEN_WIDTH-strlen(text)*6)/2, 12);
  display.setTextSize(1);
  display.print(text);
  display.setTextSize(2);
  display.setCursor((SCREEN_WIDTH - pin.length()*6*2)/2, (SCREEN_HEIGHT)/2-4);
  for(int i = 0; i < pin.length(); i++){
    display.print("*");
  }
  display.display();
  resetScreensaverTimer();
}

void displayRetryPin(){
  char label1[] = "Retry";
  char label2[20];
  sprintf(label2, "(%d attempts left)", 3 - pinTryCount);

  display.clearDisplay();
  display.setCursor((SCREEN_WIDTH-strlen(label1)*6)/2, (SCREEN_HEIGHT)/2-6);
  display.print(label1);
  display.setCursor((SCREEN_WIDTH-strlen(label2)*6)/2, (SCREEN_HEIGHT)/2+4);
  display.print(label2);
  display.display();
  resetScreensaverTimer();
}

// Function to format amount with a comma
String formatAmountWithComma(String amount) {
  int len = amount.length();

  if (len == 4) {  // Example: "1000"
    return amount.substring(0, 1) + "," + amount.substring(1);  // "1,000"
  } else if (len == 5) {  // Example: "10000"
    return amount.substring(0, 2) + "," + amount.substring(2);  // "10,000"
  } else if (len == 6) {  // Example: "100000"
    return amount.substring(0, 3) + "," + amount.substring(3);  // "100,000"
  } else if (len == 7) {  // Example: "1000000"
    return amount.substring(0, 1) + "," + amount.substring(1, 4) + "," + amount.substring(4);  // "1,000,000"
  } else if (len == 8) {  // Example: "10000000"
    return amount.substring(0, 2) + "," + amount.substring(2, 5) + "," + amount.substring(5);  // "10,000,000"
  } else {
    return amount;
  }
}

void displayMenuHome() {
  currentScreen = MENU_HOME;
  display.clearDisplay();

  // Draw the title
  display.setTextSize(2);
  display.setTextColor(WHITE);
  display.setCursor(5, 5); 
  display.print("MENU");

  // Draw the menu items
  display.setTextSize(1);
  for (int i = 0; i < menuHomeMaxItemsPerPage && (topItemIndex + i) < totalMenuHomeItems; i++) {
    int y = 30 + i * menuItemHeight;
    if (topItemIndex + i == currentItemIndex) {
      display.setCursor(5, y); 
      display.print(menuHomeItems[topItemIndex + i]);
      display.print(" <"); 
    } else {
      display.setCursor(5, y);  // Set cursor for non-selected items
      display.print(menuHomeItems[topItemIndex + i]);
    }    
  }
  display.display();
  resetScreensaverTimer();
}

void displayMenuFare() {
  currentScreen = MENU_FARE;
  display.clearDisplay();

  // Draw the menu items
  display.setTextSize(1);
  for (int i = 0; i < menuFareMaxItemsPerPage && (topItemIndex + i) < totalMenuFareItems; i++) {
    int y = 10 + i * menuItemHeight;
    if (topItemIndex + i == currentItemIndex) {
      display.setCursor(5, y); 
      display.print(menuFareItems[topItemIndex + i]);
      display.print(" <"); 
    } else {
      display.setCursor(5, y);  // Set cursor for non-selected items
      display.print(menuFareItems[topItemIndex + i]);
    }    
  }
  display.display();
  resetScreensaverTimer();
}

void scrollUp() {
  if (currentItemIndex > 0) {
    currentItemIndex--;
    if (currentItemIndex < topItemIndex) {
      topItemIndex--;
    }
  }
  switch(currentScreen){
    case(MENU_HOME):
      displayMenuHome();  // Redraw Home menu
      break;
    case(MENU_FARE):
      displayMenuFare();  // Redraw Fare menu
      break;
  }  
  resetScreensaverTimer();
}

void scrollDown() {
  switch(currentScreen){
    case(MENU_HOME):
      if (currentItemIndex < totalMenuHomeItems - 1) {
        currentItemIndex++;
        if (currentItemIndex >= topItemIndex + menuHomeMaxItemsPerPage) {
          topItemIndex++;
        }
        displayMenuHome();  // Redraw Home menu
      }
      break;
    case(MENU_FARE):
      if (currentItemIndex < totalMenuFareItems - 1) {
        currentItemIndex++;
        if (currentItemIndex >= topItemIndex + menuFareMaxItemsPerPage) {
          topItemIndex++;
        }
        displayMenuFare();  // Redraw Fare menu
      }
      break;
  }  
  resetScreensaverTimer();  
}

void resetMenuItemIndex(){
  currentItemIndex = 0; // Reset index of the currently selected item
  topItemIndex = 0; // Reset index of the topmost visible item
}

// Function to display the correct screen after exiting the screensaver
void displayCurrentScreen() {
  display.clearDisplay();
  switch(currentScreen) {
    case HOME:
      displayHomeScreen();
      break;
    case AMOUNT:
      displayEnterAmountScreen();
      break;
    case TAP_AND_PAY:
      displayTapAndPayAmountScreen();
      break;
    case PIN:
      displayPinScreen();
      break;
    case MENU_HOME:
      displayMenuHome();
      break;
    case MENU_FARE:
      displayMenuFare();
      break;
    case WALLET_BALANCE:
      displayWalletBalanceScreen();
      break;
    case FUND_WITHDRAWAL:
      displayWithdrawalScreen();
      break;
    case PREV_TRANS_STATUS:
      displayLastTransactionStatus();
      break;
  }
  display.display();
  resetScreensaverTimer();
}

void resetScreensaverTimer(){
  previousMillis = currentMillis;// Reset the timer 
}

// Next screen to display after successful/failed fare payment
void nextScreenAfterFarePayment() {
  if(isFixedAmount) { // If fare is fixed fare
    displayTapAndPayAmountScreen();
    } else {
    displayHomeScreen();
  }
}

void executeShutdownAttempt() {  
  if (keyAStillPressed && (millis() - keyAPressStartTime >= 3000)) { // Check if the button has been held down for 3 seconds
    powerOffDevice();
  }

  if(keypad.getState() == RELEASED) {
    if(millis() - keyAPressStartTime < 3000) {
      keyAStillPressed = false;
    }    
  }
}

// Set MOSFET_GPIO_PIN LOW to power off ESP32
void powerOffDevice() {
  Serial.println("Powering off...");
  displayTextScreen("Shutting Down...");
  digitalWrite(BUZZER_PIN,HIGH);
  delay(200);
  digitalWrite(BUZZER_PIN,LOW);
  delay(200);
  digitalWrite(BUZZER_PIN,HIGH);
  delay(100);
  digitalWrite(BUZZER_PIN,LOW);
  delay(100);
  digitalWrite(BUZZER_PIN,HIGH);
  delay(100);
  digitalWrite(BUZZER_PIN,HIGH);
  delay(100);
  digitalWrite(BUZZER_PIN,LOW);
  digitalWrite(MOSFET_GPIO_PIN, LOW);  // Set the PNP MOSFET gate HIGH, turning it OFF
  while(true);
}