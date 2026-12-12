// Minimal Improv Wi-Fi over BLE (https://www.improv-wifi.com/ble/).
// Home Assistant's "Improv via BLE" integration discovers the device and sends
// Wi-Fi credentials. Credentials are handed to netLoop() which connects and
// reports the result back.
#include "improv_ble.h"

#include <NimBLEDevice.h>

namespace {
const char* SVC = "00467768-6228-2272-4663-277478268000";
const char* CH_STATE = "00467768-6228-2272-4663-277478268001";
const char* CH_ERROR = "00467768-6228-2272-4663-277478268002";
const char* CH_RPC = "00467768-6228-2272-4663-277478268003";
const char* CH_RESULT = "00467768-6228-2272-4663-277478268004";
const char* CH_CAPS = "00467768-6228-2272-4663-277478268005";

enum : uint8_t { ST_AUTHORIZED = 0x03, ST_PROVISIONING = 0x04, ST_PROVISIONED = 0x05 };
enum : uint8_t { ERR_NONE = 0x00, ERR_INVALID = 0x01, ERR_UNKNOWN_CMD = 0x02, ERR_CONNECT = 0x03 };
enum : uint8_t { CMD_WIFI = 0x01 };

NimBLECharacteristic *chState, *chError, *chResult;
volatile bool pending = false;
String pSsid, pPass;
bool running = false;

void setState(uint8_t s) {
  chState->setValue(&s, 1);
  chState->notify();
  // Service data lets HA discover the device and see its state without connecting.
  uint8_t sd[6] = {s, 0x00, 0, 0, 0, 0};
  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->setServiceData(NimBLEUUID((uint16_t)0x4677), std::string((char*)sd, sizeof(sd)));
}

void setError(uint8_t e) {
  chError->setValue(&e, 1);
  chError->notify();
}

class RpcCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c, NimBLEConnInfo&) override {
    std::string v = c->getValue();
    const uint8_t* d = (const uint8_t*)v.data();
    const size_t n = v.size();
    if (n < 3 || d[1] + 3u != n) return setError(ERR_INVALID);
    uint8_t sum = 0;
    for (size_t i = 0; i < n - 1; i++) sum += d[i];
    if (sum != d[n - 1]) return setError(ERR_INVALID);
    if (d[0] != CMD_WIFI) return setError(ERR_UNKNOWN_CMD);
    // data: ssid_len, ssid, pass_len, pass
    const uint8_t* p = d + 2;
    const size_t len = d[1];
    if (len < 1 || p[0] + 2u > len) return setError(ERR_INVALID);
    const uint8_t sl = p[0];
    const uint8_t pl = p[1 + sl];
    if (sl + pl + 2u != len) return setError(ERR_INVALID);
    pSsid = "";
    for (int i = 0; i < sl; i++) pSsid += (char)p[1 + i];
    pPass = "";
    for (int i = 0; i < pl; i++) pPass += (char)p[2 + sl + i];
    setError(ERR_NONE);
    setState(ST_PROVISIONING);
    pending = true;
  }
};
}  // namespace

void improvBegin(const char* name) {
  if (running) return;
  NimBLEDevice::init(name);
  NimBLEServer* srv = NimBLEDevice::createServer();
  NimBLEService* svc = srv->createService(SVC);
  chState = svc->createCharacteristic(CH_STATE, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
  chError = svc->createCharacteristic(CH_ERROR, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
  NimBLECharacteristic* rpc = svc->createCharacteristic(CH_RPC, NIMBLE_PROPERTY::WRITE);
  rpc->setCallbacks(new RpcCb());
  chResult = svc->createCharacteristic(CH_RESULT, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
  NimBLECharacteristic* caps = svc->createCharacteristic(CH_CAPS, NIMBLE_PROPERTY::READ);
  uint8_t c = 0x00;  // no "identify" support
  caps->setValue(&c, 1);
  uint8_t e = ERR_NONE;
  chError->setValue(&e, 1);
  svc->start();

  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->addServiceUUID(SVC);
  adv->enableScanResponse(true);
  adv->setName(name);
  setState(ST_AUTHORIZED);
  adv->start();
  running = true;
}

bool improvTakePending(String& ssid, String& pass) {
  if (!pending) return false;
  ssid = pSsid;
  pass = pPass;
  pending = false;
  return true;
}

void improvFinish(bool ok, const String& url) {
  if (!running) return;
  if (!ok) {
    setError(ERR_CONNECT);
    setState(ST_AUTHORIZED);
    return;
  }
  // RPC result: cmd, data_len, str_len, str, checksum
  std::string r;
  r += (char)CMD_WIFI;
  r += (char)(url.length() + 1);
  r += (char)url.length();
  r += url.c_str();
  uint8_t sum = 0;
  for (char ch : r) sum += (uint8_t)ch;
  r += (char)sum;
  chResult->setValue((const uint8_t*)r.data(), r.size());
  chResult->notify();
  setState(ST_PROVISIONED);
}
