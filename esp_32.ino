
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <math.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

// ================= Broches materielle =================
const int DS_PIN = 23;
const int SH_CP_PIN = 18;
const int ST_CP_PIN = 5;
const int SDA_PIN = 21;
const int SCL_PIN = 22;
const int BUTTON_PIN = 4;
const int BUZZER_PIN = 25;
const int MUTE_PIN = 27;

LiquidCrystal_I2C lcd(0x27, 16, 2);

// ================= Parametres variables du jeu (recus du site Web) =================
float var_gravity = 1.0;             // Gravite
float var_maxAscent = 5.0;           // Vitesse maximale de montee
float var_maxDescent = 5.0;          // Vitesse maximale de descente
float var_maxHorizontal = 5.0;       // Vitesse horizontale maximale
float var_initialFuel = 100.0;       // Quantite initiale de carburant
float var_startAltitude = 30.0;      // Altitude initiale
float var_maxLandingSpeed = 3.0;     // Vitesse maximale d'atterrissage

// ================= Parametres fixes du jeu =================
const float INITIAL_X = 0.0;
const float MAX_ALTITUDE = 100.0; // Altitude maximale autorisee
const float MAX_HORIZONTAL_DISTANCE = 30.0;
const float THRUST_POWER = 3.0;
const float FUEL_CONSUMPTION = 5.0;
const float HORIZONTAL_DECELERATION = 0.5;
const float ROLL_DIRECTION = -1.0;
const float ROLL_DEAD_ZONE = 3.0;
const float TARGET_MIN_X = -20.0;
const float TARGET_MAX_X = 20.0;

// ================= Etat du jeu =================
enum GameState { IDLE, FLYING, SUCCESS, FAILURE };
GameState gameState = IDLE;

float altitude = 0.0;
float positionX = INITIAL_X;
float velocityX = 0.0;
float velocityY = 0.0;
float fuel = 0.0;
float targetX = 0.0;
float score = 0.0;
float rollAngle = 0.0;
float rollOffset = 0.0;
float accX = 0.0, accY = 0.0, accZ = 1.0;
bool mpuOK = false;

// ================= Bouton et gestion du temps =================
bool stableButtonState = HIGH;
bool lastRawButtonState = HIGH;
bool buttonJustPressed = false;
bool buttonJustReleased = false;
bool thrustArmed = false;
unsigned long lastDebounceTime = 0;
const unsigned long DEBOUNCE_DELAY = 40;
unsigned long previousPhysicsTime = 0;
unsigned long previousLCDTime = 0;
const unsigned long LCD_INTERVAL = 250;

// ================= Matrice LED =================
byte matrixBuffer[8] = {0};
const bool PANEL_ROTATED_90 = true;
const bool PANEL_FLIP_X = false;
const bool PANEL_FLIP_Y = true;

void startGame();
void finishMission(bool success);

// ================= Communication BLE =================
#define SERVICE_UUID        "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define TELEMETRY_UUID      "beb5483e-36e1-4688-b7f5-ea07361b26a8"
#define COMMAND_UUID        "a1b2c3d4-e5f6-7890-1234-56789abcdef0"

BLECharacteristic *pTelemetryChar;
bool deviceConnected = false;

class MyServerCallbacks: public BLEServerCallbacks {
    void onConnect(BLEServer* pServer) {
      deviceConnected = true;
      Serial.println("Raspberry Pi connecte");
    }

    void onDisconnect(BLEServer* pServer) {
      deviceConnected = false;
      Serial.println("Raspberry Pi deconnecte. Redemarrage de la diffusion.");
      pServer->getAdvertising()->start();
    }
};

class CommandCallbacks: public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic *pCharacteristic) {
      String cmd = pCharacteristic->getValue();
      cmd.trim();

      if (cmd.length() > 0) {
        Serial.print("Commande recue : ");
        Serial.println(cmd);

        if (cmd.startsWith("START")) {
          // Analyser la commande "START,g,asc,desc,hor,fuel,alt,land"
          char buf[128];
          cmd.toCharArray(buf, 128);
          char* token = strtok(buf, ",");

          token = strtok(NULL, ",");
          if (token) var_gravity = atof(token);

          token = strtok(NULL, ",");
          if (token) var_maxAscent = atof(token);

          token = strtok(NULL, ",");
          if (token) var_maxDescent = atof(token);

          token = strtok(NULL, ",");
          if (token) var_maxHorizontal = atof(token);

          token = strtok(NULL, ",");
          if (token) var_initialFuel = atof(token);

          token = strtok(NULL, ",");
          if (token) var_startAltitude = atof(token);

          token = strtok(NULL, ",");
          if (token) var_maxLandingSpeed = atof(token);

          Serial.println("Nouveaux parametres charges !");
          if (gameState != FLYING) startGame();

        } else if (cmd == "ABORT") {
          if (gameState == FLYING) {
            gameState = FAILURE;
            finishMission(false);
          }
        }
      }
    }
};

// ================= Initialisation BLE =================
void setupBLE() {
  BLEDevice::init("ESP32_Lander");
  BLEDevice::setMTU(128);

  BLEServer *pServer = BLEDevice::createServer();
  pServer->setCallbacks(new MyServerCallbacks());

  BLEService *pService = pServer->createService(SERVICE_UUID);

  pTelemetryChar = pService->createCharacteristic(
                     TELEMETRY_UUID,
                     BLECharacteristic::PROPERTY_NOTIFY
                   );

  pTelemetryChar->addDescriptor(new BLE2902());

  BLECharacteristic *pCommandChar = pService->createCharacteristic(
                                      COMMAND_UUID,
                                      BLECharacteristic::PROPERTY_WRITE
                                    );

  pCommandChar->setCallbacks(new CommandCallbacks());

  pService->start();

  BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->setScanResponse(true);
  pAdvertising->start();

  Serial.println("Service BLE demarre. En attente de connexion...");
}

// ================= Matrice LED et physique =================
void send595(byte colData, byte rowData) {
  digitalWrite(ST_CP_PIN, LOW);
  shiftOut(DS_PIN, SH_CP_PIN, MSBFIRST, rowData);
  shiftOut(DS_PIN, SH_CP_PIN, MSBFIRST, colData);
  digitalWrite(ST_CP_PIN, HIGH);
}

void clearMatrix() {
  for (int i = 0; i < 8; i++) matrixBuffer[i] = 0;
}

void drawPixel(int x, int y) {
  if (x < 0 || x > 7 || y < 0 || y > 7) return;

  if (PANEL_FLIP_X) x = 7 - x;
  if (PANEL_FLIP_Y) y = 7 - y;

  if (PANEL_ROTATED_90) matrixBuffer[x] |= (byte)(1 << y);
  else matrixBuffer[7 - y] |= (byte)(1 << x);
}

void scanMatrix() {
  for (int r = 0; r < 8; r++) {
    send595(0x00, 0xFF);

    byte rowData = ~(1 << r);
    byte colData = matrixBuffer[r];

    send595(colData, rowData);
    delayMicroseconds(800);
  }

  send595(0x00, 0xFF);
}

int worldXToColumn(float x) {
  float normalized = (x + MAX_HORIZONTAL_DISTANCE) / (2.0 * MAX_HORIZONTAL_DISTANCE);
  return constrain(round(normalized * 7.0), 0, 7);
}

int altitudeToRow(float h) {
  float value = constrain(h, 0.0, MAX_ALTITUDE);
  return constrain(7 - round(value / MAX_ALTITUDE * 7.0), 0, 7);
}

void drawTarget() {
  int targetColumn = worldXToColumn(targetX);

  drawPixel(targetColumn - 1, 7);
  drawPixel(targetColumn, 7);
  drawPixel(targetColumn + 1, 7);
  drawPixel(targetColumn, 6);
}

void drawShuttle() {
  drawPixel(worldXToColumn(positionX), altitudeToRow(altitude));
}

void drawSuccess() {
  drawPixel(2,2);
  drawPixel(5,2);
  drawPixel(1,4);
  drawPixel(2,5);
  drawPixel(3,6);
  drawPixel(4,6);
  drawPixel(5,5);
  drawPixel(6,4);
}

void drawFailureX() {
  for (int i = 1; i < 7; i++) {
    drawPixel(i,i);
    drawPixel(7-i,i);
  }
}

void updateMiniMap() {
  clearMatrix();

  if (gameState == FAILURE) {
    drawFailureX();
    return;
  }

  if (gameState == SUCCESS) {
    drawSuccess();
    return;
  }

  drawTarget();
  drawShuttle();
}

// ================= Capteur MPU6050 =================
bool initMPU6050() {
  Wire.beginTransmission(0x68);
  Wire.write(0x6B);
  Wire.write(0x00);

  return Wire.endTransmission() == 0;
}

bool readMPU6050() {
  Wire.beginTransmission(0x68);
  Wire.write(0x3B);

  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(0x68, 6) != 6) return false;

  int16_t rawAX = (Wire.read() << 8) | Wire.read();
  int16_t rawAY = (Wire.read() << 8) | Wire.read();
  int16_t rawAZ = (Wire.read() << 8) | Wire.read();

  accX = rawAX / 16384.0;
  accY = rawAY / 16384.0;
  accZ = rawAZ / 16384.0;

  rollAngle = (atan2(accY, accZ) * 180.0 / PI) - rollOffset;
  rollAngle *= ROLL_DIRECTION;

  if (fabs(rollAngle) < ROLL_DEAD_ZONE) rollAngle = 0.0;

  return true;
}

void calibrateMPU6050() {
  float totalRoll = 0.0;
  int validSamples = 0;

  for (int i = 0; i < 100; i++) {
    if (readMPU6050()) {
      totalRoll += atan2(accY, accZ) * 180.0 / PI;
      validSamples++;
    }

    delay(10);
  }

  if (validSamples > 0) rollOffset = totalRoll / validSamples;
}

// ================= Gestion du bouton =================
void readButton() {
  buttonJustPressed = false;
  buttonJustReleased = false;

  bool rawState = digitalRead(BUTTON_PIN);

  if (rawState != lastRawButtonState) {
    lastDebounceTime = millis();
    lastRawButtonState = rawState;
  }

  if (millis() - lastDebounceTime >= DEBOUNCE_DELAY) {
    if (rawState != stableButtonState) {
      stableButtonState = rawState;

      if (stableButtonState == LOW) buttonJustPressed = true;
      else buttonJustReleased = true;
    }
  }

  if (buttonJustReleased && gameState == FLYING) {
    thrustArmed = true;
  }
}

// ================= Reinitialisation du jeu =================
void resetGame() {
  altitude = var_startAltitude; // Utiliser l'altitude initiale recue du site Web
  positionX = INITIAL_X;
  velocityX = 0;
  velocityY = 0;
  fuel = var_initialFuel;       // Utiliser la quantite de carburant recue du site Web

  score = 0;
  rollAngle = 0;
  thrustArmed = false;

  gameState = IDLE;
  previousPhysicsTime = millis();
  clearMatrix();
}

// ================= Demarrage du jeu =================
void startGame() {
  resetGame();

  targetX = random((long)TARGET_MIN_X, (long)TARGET_MAX_X + 1);

  gameState = FLYING;
  previousPhysicsTime = millis();

  Serial.print("Mission commencee. Cible : ");
  Serial.println(targetX);
}

// ================= Fin de la mission =================
void finishMission(bool success) {
  if (success) {
    gameState = SUCCESS;
    score = fabs(positionX - targetX);
  } else {
    gameState = FAILURE;
  }

  thrustArmed = false;
  clearMatrix();
  updateMiniMap();
}

// ================= Mise a jour de la physique =================
void updatePhysics() {
  if (gameState != FLYING) return;

  unsigned long currentTime = millis();

  float dt = constrain(
    (currentTime - previousPhysicsTime) / 1000.0,
    0.001,
    0.05
  );

  previousPhysicsTime = currentTime;

  bool engineOn = (stableButtonState == LOW && thrustArmed && fuel > 0.0);

  float accelerationX = 0.0;
  float accelerationY = -var_gravity; // Utiliser la gravite dynamique

  if (engineOn) {
    float angleRad = rollAngle * PI / 180.0;

    accelerationX = THRUST_POWER * sin(angleRad);
    accelerationY = THRUST_POWER * cos(angleRad) - var_gravity;

    fuel -= FUEL_CONSUMPTION * dt;

    if (fuel < 0.0) fuel = 0.0;

  } else {
    if (velocityX > 0.0) {
      velocityX -= HORIZONTAL_DECELERATION * dt;
      if (velocityX < 0.0) velocityX = 0.0;
    }
    else if (velocityX < 0.0) {
      velocityX += HORIZONTAL_DECELERATION * dt;
      if (velocityX > 0.0) velocityX = 0.0;
    }
  }

  if (engineOn) velocityX += accelerationX * dt;

  velocityY += accelerationY * dt;

  // Appliquer les limites de vitesse dynamiques
  velocityX = constrain(velocityX, -var_maxHorizontal, var_maxHorizontal);
  velocityY = constrain(velocityY, -var_maxDescent, var_maxAscent);

  positionX += velocityX * dt;
  altitude += velocityY * dt;

  if (positionX < -MAX_HORIZONTAL_DISTANCE ||
      positionX > MAX_HORIZONTAL_DISTANCE ||
      altitude > MAX_ALTITUDE) {
    finishMission(false);
    return;
  }

  if (altitude <= 0.0) {
    altitude = 0.0;

    float landingSpeed = sqrt(velocityX * velocityX + velocityY * velocityY);

    finishMission(landingSpeed <= var_maxLandingSpeed); // Utiliser le seuil d'atterrissage dynamique
  }
}

// ================= Mise a jour de l'ecran LCD =================
void updateLCD() {
  if (millis() - previousLCDTime < LCD_INTERVAL) return;
  previousLCDTime = millis();

  char l1[17], l2[17];

  // Jeu en attente : appuyer sur le bouton pour commencer
  if (gameState == IDLE) {
    snprintf(l1, 17, "SPACE LANDER");
    snprintf(l2, 17, "APPUYEZ BOUTON");
  }

  // Mission en cours
  else if (gameState == FLYING) {
    snprintf(l1, 17, "ALT:%4.1f F:%3.0f", altitude, fuel);
    snprintf(l2, 17, "R:%3.0f VX:%4.1f", rollAngle, velocityX);
  }

  // Atterrissage reussi
  else if (gameState == SUCCESS) {
    snprintf(l1, 17, "REUSSITE SC:%4.1f", score);
    snprintf(l2, 17, "APPUYEZ REPRISE");
  }

  // Mission echouee
  else {
    snprintf(l1, 17, "MISSION ECHOUEE");
    snprintf(l2, 17, "APPUYEZ REPRISE");
  }

  // Actualiser la premiere ligne
  lcd.setCursor(0, 0);
  lcd.print("                ");
  lcd.setCursor(0, 0);
  lcd.print(l1);

  // Actualiser la deuxieme ligne
  lcd.setCursor(0, 1);
  lcd.print("                ");
  lcd.setCursor(0, 1);
  lcd.print(l2);
}
// ================= Initialisation generale =================
void setup() {
  Serial.begin(115200);

  pinMode(DS_PIN, OUTPUT);
  pinMode(SH_CP_PIN, OUTPUT);
  pinMode(ST_CP_PIN, OUTPUT);

  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(MUTE_PIN, INPUT_PULLUP);

  Wire.begin(SDA_PIN, SCL_PIN);

  lcd.init();
  lcd.backlight();
  lcd.print("INITIALISATION");

  mpuOK = initMPU6050();

  if (mpuOK) calibrateMPU6050();

  randomSeed(analogRead(34));

  resetGame();

  stableButtonState = digitalRead(BUTTON_PIN);
  lastRawButtonState = stableButtonState;

  previousPhysicsTime = millis();

  setupBLE();
}

// ================= Boucle principale =================
void loop() {
  readButton();

  if (mpuOK) readMPU6050();

  if (gameState == IDLE && buttonJustPressed) {
    startGame();
  }
  else if ((gameState == FAILURE || gameState == SUCCESS) && buttonJustPressed) {
    startGame();
  }

  if (gameState == FLYING) {
    updatePhysics();
  }

  updateMiniMap();
  updateLCD();
  scanMatrix();

  // Gestion de l'alarme sonore
  bool muted = (digitalRead(MUTE_PIN) == LOW);

  if (gameState == FLYING && !muted &&
      (fuel <= 15.0 || (velocityY < -3.0 && altitude < 15.0))) {
    tone(BUZZER_PIN, 2000);
  } else {
    noTone(BUZZER_PIN);
  }

  // Transmission des donnees de telemetrie par BLE
  static unsigned long lastTelemetry = 0;

  if (deviceConnected && millis() - lastTelemetry > 200) {
    lastTelemetry = millis();

    char msg[60];

    snprintf(msg, 60, "%d,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f",
             (int)gameState,
             altitude,
             velocityX,
             velocityY,
             fuel,
             positionX,
             targetX);

    pTelemetryChar->setValue((uint8_t*)msg, strlen(msg));
    pTelemetryChar->notify();
  }
}
