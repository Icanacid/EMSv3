
#include "mqttManager.h"

#include <ESP32MQTTClient.h>
#include <string.h>

#include "esp_idf_version.h"

#define MQTT_MAX_SUBSCRIPTIONS 10
#define MQTT_TOPIC_MAX_SIZE 128

typedef struct {
  char topic[MQTT_TOPIC_MAX_SIZE];
  uint8_t qos;

} MQTTSubscription_t;

// Internal MQTT instance
static ESP32MQTTClient mqttClient;

// Subscription storage
static MQTTSubscription_t subscriptions[MQTT_MAX_SUBSCRIPTIONS];

static uint8_t subscriptionCount = 0;
static bool initialized = false;

static portMUX_TYPE subscriptionMux = portMUX_INITIALIZER_UNLOCKED;

// --------------------------------------------------
// Internal subscription function
// --------------------------------------------------

static bool subscribeTopic(const char* topic, uint8_t qos) {
  return mqttClient.subscribe(
      topic,
      [](const std::string& payload) {
        // Message callback will be implemented later.
      },
      qos);
}

// --------------------------------------------------
// MQTT connection callback
// --------------------------------------------------

void onMqttConnect(esp_mqtt_client_handle_t client) {
  if (!mqttClient.isMyTurn(client)) {
    return;
  }

  Serial.println("[MQTT] Connected");

  MQTTSubscription_t registeredTopics[MQTT_MAX_SUBSCRIPTIONS];

  uint8_t count = 0;

  portENTER_CRITICAL(&subscriptionMux);

  count = subscriptionCount;

  memcpy(registeredTopics, subscriptions, sizeof(subscriptions));

  portEXIT_CRITICAL(&subscriptionMux);

  for (uint8_t i = 0; i < count; i++) {
    subscribeTopic(registeredTopics[i].topic, registeredTopics[i].qos);
  }
}

// --------------------------------------------------
// MQTT event handler
// --------------------------------------------------

#if ESP_IDF_VERSION < ESP_IDF_VERSION_VAL(5, 0, 0)

esp_err_t handleMQTT(esp_mqtt_event_handle_t event) {
  mqttClient.onEventCallback(event);

  return ESP_OK;
}

#else

void handleMQTT(void* handler_args, esp_event_base_t base, int32_t event_id, void* event_data) {
  (void)base;
  (void)event_id;

  auto* client = static_cast<ESP32MQTTClient*>(handler_args);

  auto* event = static_cast<esp_mqtt_event_handle_t>(event_data);

  client->onEventCallback(event);
}

#endif

// --------------------------------------------------
// MQTTManager implementation
// --------------------------------------------------

bool MQTTManager::begin() {
  if (initialized) {
    return true;
  }

  char brokerURI[128];

  snprintf(brokerURI, sizeof(brokerURI), "mqtt://%s:%u", SERVER_URL, SERVER_PORT);

  mqttClient.setURI(brokerURI, SERVER_AUTH_USER, SERVER_AUTH_PASS);

  mqttClient.setMqttClientName(SERVER_CLIENT_ID);
  mqttClient.setKeepAlive(60);

  mqttClient.loopStart();

  initialized = true;

  return true;
}

bool MQTTManager::publish(const uint8_t* payload, size_t length, uint8_t qos, bool retain) {
  if (payload == nullptr || length == 0 || !isConnected()) {
    return false;
  }

  // Konstruktor (pointer, length) menjaga byte 0x00 tetap ikut terkirim
  std::string body(reinterpret_cast<const char*>(payload), length);

  return mqttClient.publish(SERVER_PUB_TOPIC, body, qos, retain);
}

bool MQTTManager::subscribe(uint8_t qos) {
  if (!initialized || SERVER_SUB_TOPIC == nullptr) {
    return false;
  }

  if (strlen(SERVER_SUB_TOPIC) >= MQTT_TOPIC_MAX_SIZE) {
    return false;
  }

  bool alreadyRegistered = false;
  bool registered = false;

  portENTER_CRITICAL(&subscriptionMux);

  for (uint8_t i = 0; i < subscriptionCount; i++) {
    if (strcmp(subscriptions[i].topic, SERVER_SUB_TOPIC) == 0) {
      alreadyRegistered = true;
      break;
    }
  }

  if (!alreadyRegistered && subscriptionCount < MQTT_MAX_SUBSCRIPTIONS) {
    strcpy(subscriptions[subscriptionCount].topic, SERVER_SUB_TOPIC);

    subscriptions[subscriptionCount].qos = qos;

    subscriptionCount++;

    registered = true;
  }

  portEXIT_CRITICAL(&subscriptionMux);

  if (!alreadyRegistered && !registered) {
    return false;
  }

  if (isConnected()) {
    return subscribeTopic(SERVER_SUB_TOPIC, qos);
  }

  return true;
}

bool MQTTManager::isConnected() { return initialized && mqttClient.isConnected(); }
