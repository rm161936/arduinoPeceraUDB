#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <RTClib.h>
#include <DHT.h>
#include <Servo.h>

//DATOS PARA EMULACION DE FUNCIONAMIENTO
#define TANK_HEIGHT_CM 30   // Altura desde el sensor hasta el fondo

//ESTADOS GENERALES
#define TURN_ON HIGH
#define TURN_OFF LOW

// ===== DEFINICIÓN DE PINES =====
#define DHT_PIN 2           // Sensor de temperatura DHT22 (reemplaza sensor sumergible)
#define DHT_TYPE DHT22
#define LDR_PIN A0          // Fotorresistencia
#define TRIG_PIN 3          // Sensor ultrasónico - Trigger
#define ECHO_PIN 4          // Sensor ultrasónico - Echo
#define RELAY_HEATER 5      // Relé para calentador
#define RELAY_LIGHTS 6      // Relé para luces LED
#define RELAY_PUMP 7        // Relé para bomba de agua
#define SERVO_PIN 9         // Servo para dispensador de comida

// ===== CONFIGURACIONES =====
#define TEMP_MIN 24.0       // Temperatura mínima deseada (°C)
#define TEMP_MAX 26.0       // Temperatura máxima deseada (°C)
#define WATER_LOW_THRESHOLD 8   // Encender bomba si agua baja demasiado
#define WATER_FILL_STOP     5   // Detener bomba cuando llegue al nivel deseado
#define LDR_THRESHOLD 450   // Umbral de luz para activar luces (0-1023)
#define FEED_HOUR_1 8       // Primera hora de alimentación
#define FEED_HOUR_2 18      // Segunda hora de alimentación
#define FEED_MINUTE 30       // Minuto de alimentación

// ===== OBJETOS =====
LiquidCrystal_I2C lcd(0x27, 16, 2);  // LCD I2C
RTC_DS1307 rtc;                       // Reloj de tiempo real
DHT dht(DHT_PIN, DHT_TYPE);          // Sensor de temperatura
Servo servoFeeder;                    // Servo para alimentador

// ===== VARIABLES GLOBALES =====
float currentTemp = 0;
int lightLevel = 0;
float waterDistance = 0;    // Distancia medida por el sensor (en aire)
float waterHeight = 0;      // Altura real del agua
bool heaterState = false;
bool lightsState = false;
bool pumpState = false;
bool fedToday1 = false;
bool fedToday2 = false;
unsigned long lastUpdate = 0;
unsigned long lcdUpdateInterval = 15000;  // Actualizar LCD cada 15 segundos
int lcdScreen = 0;  // Para alternar información en LCD

void setup() {
  Serial.begin(9600);
  
  // Inicializar LCD
  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcd.print("Sistema Acuario");
  lcd.setCursor(0, 1);
  lcd.print("Iniciando...");
  delay(2000);
  
  // Inicializar RTC
  if (!rtc.begin()) {
    lcd.clear();
    lcd.print("Error RTC!");
    while (1);
  }
  
  if (!rtc.isrunning()) {
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }
  
  // Inicializar DHT
  dht.begin();
  
  // Configurar pines de relés
  pinMode(RELAY_HEATER, OUTPUT);
  pinMode(RELAY_LIGHTS, OUTPUT);
  pinMode(RELAY_PUMP, OUTPUT);

  //RELAYS APAGADOS = LOW POR PRESENTACIÓN
  digitalWrite(RELAY_HEATER, TURN_OFF);
  digitalWrite(RELAY_LIGHTS, TURN_OFF);
  digitalWrite(RELAY_PUMP, TURN_OFF);
  
  // Configurar sensor ultrasónico
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  
  // Configurar servo
  servoFeeder.attach(SERVO_PIN);
  servoFeeder.write(0);  // Posición inicial
  
  lcd.clear();
  lcd.print("Sistema Listo!");
  delay(1000);
}

void loop() {
  DateTime now = rtc.now();
  
  // Leer sensores
  readTemperature();
  readLightLevel();
  readWaterLevel();
  
  // Control de temperatura
  controlTemperature();
  
  // Control de iluminación
  controlLights();
  
  // Control de nivel de agua
  controlWaterLevel();
  
  // Control de alimentación
  controlFeeding(now);
  
  // Actualizar LCD
  if (millis() - lastUpdate > lcdUpdateInterval) {
    updateLCD(now);
    lastUpdate = millis();
  }
  
  // Resetear flags de alimentación a medianoche
  if (now.hour() == 0 && now.minute() == 0) {
    fedToday1 = false;
    fedToday2 = false;
  }
  
  delay(500);
}

// ===== FUNCIONES DE LECTURA DE SENSORES =====
void readTemperature() {
  float temp = dht.readTemperature();
  if (!isnan(temp)) {
    currentTemp = temp;
  }
}

void readLightLevel() {
  lightLevel = analogRead(LDR_PIN);
}

void readWaterLevel() {
  digitalWrite(TRIG_PIN, TURN_OFF);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, TURN_ON);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, TURN_OFF);
  
  long duration = pulseIn(ECHO_PIN, TURN_ON);
  waterDistance = duration * 0.034 / 2;  // Distancia en cm (en aire)

  // Convertir distancia a altura REAL del agua
  waterHeight = TANK_HEIGHT_CM - waterDistance;

  if (waterHeight < 0) waterHeight = 0;               // evitar negativos
  if (waterHeight > TANK_HEIGHT_CM) waterHeight = TANK_HEIGHT_CM; // evitar valores absurdos
}

// ===== FUNCIONES DE CONTROL =====
void controlTemperature() {
  if (currentTemp < TEMP_MIN && !heaterState) {
    digitalWrite(RELAY_HEATER, TURN_ON);  // Activar calentador
    heaterState = true;
    Serial.println("Calentador: ON");
  } else if (currentTemp > TEMP_MAX && heaterState) {
    digitalWrite(RELAY_HEATER, TURN_OFF);  // Desactivar calentador
    heaterState = false;
    Serial.println("Calentador: OFF");
  }
}

void controlLights() {
  // Encender luces si hay poca luz ambiental
  if (lightLevel < LDR_THRESHOLD && !lightsState) {
    digitalWrite(RELAY_LIGHTS, TURN_ON);  // Activar luces
    lightsState = true;
    Serial.println("Luces: ON");
  } else if (lightLevel >= LDR_THRESHOLD && lightsState) {
    digitalWrite(RELAY_LIGHTS, TURN_OFF);  // Desactivar luces
    lightsState = false;
    Serial.println("Luces: OFF");
  }
}

void controlWaterLevel() {
  // Si el nivel es muy bajo, activar bomba
  // Agua está baja (distancia mayor a 8 cm)
  if (waterDistance > WATER_LOW_THRESHOLD && !pumpState) {
    digitalWrite(RELAY_PUMP, TURN_ON);  // Activar bomba
    pumpState = true;
    Serial.println("Bomba: ON - Agua baja, rellenando...");
  } 
  // Agua ya llegó al nivel deseado (distancia <= 5 cm)
  else if (waterDistance <= WATER_FILL_STOP && pumpState) {
    digitalWrite(RELAY_PUMP, TURN_OFF);  // Desactivar bomba
    pumpState = false;
    Serial.println("Bomba: OFF - Nivel OK");
  }
}

void controlFeeding(DateTime now) {
  // Primera alimentación
  if (now.hour() == FEED_HOUR_1 && now.minute() == FEED_MINUTE && !fedToday1) {
    feedFish();
    fedToday1 = true;
    Serial.println("Alimentacion 1 completada");
  }
  
  // Segunda alimentación
  if (now.hour() == FEED_HOUR_2 && now.minute() == FEED_MINUTE && !fedToday2) {
    feedFish();
    fedToday2 = true;
    Serial.println("Alimentacion 2 completada");
  }
}

void feedFish() {
  lcd.clear();
  lcd.print("Alimentando...");
  
  // Mover servo para dispensar comida
  servoFeeder.write(90);   // Abrir dispensador
  delay(1000);
  servoFeeder.write(0);    // Cerrar dispensador
  
  delay(1000);
}

// ===== FUNCIÓN DE ACTUALIZACIÓN LCD =====
void updateLCD(DateTime now) {
  lcd.clear();
  
  // Alternar entre dos pantallas de información
  if (lcdScreen == 0) {
    // Pantalla 1: Temperatura y Hora
    lcd.setCursor(0, 0);
    lcd.print("T:");
    lcd.print(currentTemp, 1);
    lcd.print("C CALN:");
    if (heaterState) lcd.print("ON ");
    else lcd.print("OFF");
    
    lcd.setCursor(0, 1);
    char timeStr[16];
    sprintf(timeStr, "%02d:%02d:%02d", now.hour(), now.minute(), now.second());
    lcd.print(timeStr);
    lcd.print(" ILM:");
    if (lightsState) lcd.print("ON");
    else lcd.print("OFF");
    
    lcdScreen = 1;
  } else {
    // Pantalla 2: Próxima comida y nivel de agua
    lcd.setCursor(0, 0);
    lcd.print("Prox.Cmda ");
    if (!fedToday1) {
      char feedTime[6];
      sprintf(feedTime, "H%02d:%02d", FEED_HOUR_1, FEED_MINUTE);
      lcd.print(feedTime);
    } else if (!fedToday2) {
      char feedTime[6];
      sprintf(feedTime, "%02d:%02d", FEED_HOUR_2, FEED_MINUTE);
      lcd.print(feedTime);
    } else {
      lcd.print("--");
    }
    
    lcd.setCursor(0, 1);
    lcd.print("Nvl:");
    lcd.print(waterHeight, 1);
    lcd.print("CM");
    if (pumpState) lcd.print(" B:ON");
    else lcd.print(" B:OFF");
    
    lcdScreen = 0;
  }
}