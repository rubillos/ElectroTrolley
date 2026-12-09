#include "TrolleyBLE.h"
#include <NimBLEDevice.h>
#include <atomic>
#include <cstring>
#include <freertos/queue.h>

namespace TrolleyBLE {
namespace {
using namespace TrolleyProtocol;
NimBLECharacteristic* stateCharacteristic = nullptr;
NimBLECharacteristic* resultCharacteristic = nullptr;
NimBLECharacteristic* motorSettingsCharacteristic = nullptr;
std::array<uint8_t, 6> lastState{};
std::array<uint8_t, 5> lastMotorSettings{};
std::atomic<bool> hasConnection{false};
std::atomic<uint32_t> session{0};
std::atomic<uint16_t> controllingConnection{BLE_HS_CONN_HANDLE_NONE};
struct Request {
    uint8_t bytes[4];
    size_t length;
    uint16_t connection;
    uint32_t session;
};
StaticQueue_t queueStorage;
uint8_t queueBytes[sizeof(Request)];
QueueHandle_t requests = nullptr;

void result(const Request& request, Status status) {
    const uint8_t bytes[] = {version, request.bytes[1], request.bytes[2], uint8_t(status)};
    resultCharacteristic->setValue(bytes, sizeof(bytes));
    resultCharacteristic->indicate(request.connection);
}

class ServerCallbacks : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer* server, NimBLEConnInfo& connection) override {
        if (hasConnection.load()) {
            server->disconnect(connection.getConnHandle());
            return;
        }
        controllingConnection.store(connection.getConnHandle());
        session.fetch_add(1);
        hasConnection.store(true);
    }
    void onDisconnect(NimBLEServer*, NimBLEConnInfo& connection, int) override {
        if (connection.getConnHandle() != controllingConnection.load()) return;
        hasConnection.store(false);
        controllingConnection.store(BLE_HS_CONN_HANDLE_NONE);
        session.fetch_add(1);
    }
} serverCallbacks;

class CommandCallbacks : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* characteristic, NimBLEConnInfo& connection) override {
        if (connection.getConnHandle() != controllingConnection.load()) return;
        const auto value = characteristic->getValue();
        if (value.size() < 3) return; // No complete header to acknowledge.
        Request request{};
        request.length = value.size();
        request.connection = connection.getConnHandle();
        request.session = session.load();
        memcpy(request.bytes, value.data(), std::min<size_t>(value.size(), sizeof(request.bytes)));
        if (xQueueSend(requests, &request, 0) != pdTRUE) result(request, Status::Busy);
    }
} commandCallbacks;
}

bool begin(const TrolleyProtocol::State& initialState) {
    using namespace TrolleyProtocol;
    requests = xQueueCreateStatic(1, sizeof(Request), queueBytes, &queueStorage);
    if (!requests || !NimBLEDevice::init("ElectroTrolley")) return false;
    auto* server = NimBLEDevice::createServer();
    if (!server) return false;
    server->setCallbacks(&serverCallbacks);
    server->advertiseOnDisconnect(true);
    auto* service = server->createService(serviceUUID);
    if (!service) return false;
    auto* command = service->createCharacteristic(commandUUID, NIMBLE_PROPERTY::WRITE);
    resultCharacteristic = service->createCharacteristic(resultUUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::INDICATE);
    stateCharacteristic = service->createCharacteristic(stateUUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
    auto* themeCatalog = service->createCharacteristic(catalogUUID, NIMBLE_PROPERTY::READ);
    motorSettingsCharacteristic = service->createCharacteristic(motorSettingsUUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
    if (!command || !resultCharacteristic || !stateCharacteristic || !themeCatalog || !motorSettingsCharacteristic) return false;
    command->setCallbacks(&commandCallbacks);
    lastState = initialState.bytes();
    stateCharacteristic->setValue(lastState.data(), lastState.size());
    lastMotorSettings = initialState.motor.bytes();
    motorSettingsCharacteristic->setValue(lastMotorSettings.data(), lastMotorSettings.size());
    const uint8_t emptyResult[] = {version, 0, 0, 255};
    resultCharacteristic->setValue(emptyResult, sizeof(emptyResult));
    const auto entries = catalog();
    themeCatalog->setValue(entries.data(), entries.size());
    if (!server->start()) return false;
    auto* advertising = NimBLEDevice::getAdvertising();
    advertising->enableScanResponse(true);
    return advertising->addServiceUUID(serviceUUID) && advertising->setName("ElectroTrolley") && advertising->start();
}

bool connected() { return hasConnection.load(); }

void publish(const TrolleyProtocol::State& state) {
    if (!stateCharacteristic || !motorSettingsCharacteristic) return;
    const auto bytes = state.bytes();
    if (bytes != lastState) {
        lastState = bytes;
        stateCharacteristic->setValue(bytes.data(), bytes.size());
        if (connected()) stateCharacteristic->notify();
    }
    const auto motor = state.motor.bytes();
    if (motor != lastMotorSettings) {
        lastMotorSettings = motor;
        motorSettingsCharacteristic->setValue(motor.data(), motor.size());
        if (connected()) motorSettingsCharacteristic->notify();
    }
}

void poll(TrolleyProtocol::State (*readState)(), TrolleyProtocol::Status (*apply)(const TrolleyProtocol::Command&)) {
    if (!requests) return;
    Request request{};
    if (xQueueReceive(requests, &request, 0) != pdTRUE) return;
    // A queued command from a lost connection must not move the trolley later.
    if (!connected() || request.session != session.load()) return;
    TrolleyProtocol::Command command;
    auto status = TrolleyProtocol::decode(request.bytes, request.length, command);
    if (status == TrolleyProtocol::Status::OK) status = apply(command);
    publish(readState());
    result(request, status);
}
} // namespace TrolleyBLE
