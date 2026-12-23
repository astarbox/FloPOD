//
// Pulsar Imaging Pod
//
// Copyright © 2026 AStarBox. All rights reserved.
//

//
// Board Settings (Tools menu):
// --------------------------------
// Board:            ESP32S3 Dev Module
// Flash Size:       8MB
// Partition Scheme: Default 8MB  (3MB APP/1.5MB SPIFFS)
// --------------------------------
//

#include "config.h"
#include "powerManagement.h"
#include "podController.h"
#include "environment.h"
#include "PodAPI.h"
#include "ioExpander.h"

// OTA update web server
WebServer OTA_httpServer(OTA_PORT);
HTTPUpdateServer *OTA_httpUpdater;

String sLocalIPAdress = "";
WIFIConfig	wifiApConfig;
WIFIConfig	wifiClientConfig;
IPConfig	wifiClientIpConfig;
IPConfig	ethernetClientIpConfig;
PowerConfig powerConfig;
Configuration podConfiguration;


// include Alpaca here so it gets the definition above.
#include "AlpacaAPI.h"

// interrupt handlers
void magnetHandler();
void overCurrentAlarm();
void mainOverCurrentAlarm();
volatile bool bOcTriggered = false;
volatile bool bMainOcTriggered = false;
volatile bool bMagnetTriggered = false;

// FreeRTOS task
void MotorTask(void *);
void PowerTask(void *);
void EnvTask(void *);

// network config functions
bool initEthernetChip();
void configureEthernet();
bool initEthernet(bool bUseDHCP, IPAddress ip, IPAddress dns, IPAddress gateway, IPAddress subnetMask);
void configureWiFi(bool bDualMode);

// Environment global variables
float fTemperature;
float fHumidity;
float rainSensorValuePf;

// power tasks
void chackAllDc();
void turnAllDcOff();

volatile bool bRestartServers = false;
void startServers();

uint32_t last_ota_time = 0;

void setup()
{
#ifdef DEBUG
	DebugPort.begin(115200);
#endif
	// Start I2C
	Wire.begin();

	// configure all pins
	globalPodConfig = new PodConfig();
	globalPodConfig->LoadPodConfig(podConfiguration);
	podHostname = "ImagingPod-" + String(podConfiguration.serialNum, HEX) ;

	DBPrintln("========== SETUP ==========");
	// start the network stack so all server sees all interfaces.
	Network.begin();
	// configure the Ethernet cxonnection if the W5500 is present
	initEthernetChip();
	DBPrintln("========== Ethernet done ==========");

	// Start local hostspot and connect to local wifi if configured and available
	// Ionfigure wifi as client and hotspot
	configureWiFi(true);

	// create object to access IO Expanders
	IoExpanders = new ioExpander();

	// create new power controller, it will be used by the PodController
	podPowerController = new powerPorts();

	// create Pod controller
	podController = new PodController();

	// start servers (API, Alpaca, OTA update)
	startServers();

	// create tasks fo core 0
	xTaskCreatePinnedToCore(MotorTask, "MotorTask", 10000, NULL, 8, NULL,  0); // priority 8 (medium) on Core 0
	xTaskCreatePinnedToCore(PowerTask, "PowerTask", 10000, NULL, 16, NULL,  0); // priority 16 (High) on Core 0
	xTaskCreatePinnedToCore(EnvTask, "EnvTask", 10000, NULL, 12, NULL,  0); // priority 12 (between medium and high) on Core 0

}

// core 1 main loop, wait for firmware upgrade
void loop()
{
	const TickType_t xDelay = 1 / portTICK_PERIOD_MS;
	if(bRestartServers) {
		startServers();
	}

	OTA_httpServer.handleClient();
	vTaskDelay(xDelay);
	taskYIELD();
}

void startServers()
{
	if(bRestartServers){
		if(pod_ApiServer) {
			pod_ApiServer->stopServer();
			delete pod_ApiServer;
			pod_ApiServer = nullptr;
		}

		if(podConfiguration.alpacaEnabled)
			stopAlpaca(xHandleAlpacaDiscovery, xHandleAlpacaDApi);

		if(OTA_httpUpdater) {
			OTA_httpServer.stop();
			delete OTA_httpUpdater;
			OTA_httpUpdater = nullptr;
		}
		MDNS.end();
		bRestartServers = false;
	}

	// create API server
	pod_ApiServer = new PodAPIServer();
	pod_ApiServer->startServer();
	// Start mDNS
	MDNS.begin(podHostname.c_str());
	MDNS.addService("http", "tcp", POD_API_PORT); // web ui and API

	// ***** if Alpaca is enabled (TBD) ****
	// start Alpaca on all interfaces.
	if(podConfiguration.alpacaEnabled)
		startAlpaca(xHandleAlpacaDiscovery, xHandleAlpacaDApi);


	DBPrintln("OTA Update server started on port " + String(OTA_PORT));
	OTA_httpUpdater = new HTTPUpdateServer();
	OTA_httpUpdater->setup(&OTA_httpServer);
	OTA_httpServer.begin();
	MDNS.addService("OTA_update", "tcp", OTA_PORT);
	MDNS.addServiceTxt("OTA_update", "tcp", "url", "http://" + podHostname + ".local:" + String(OTA_PORT) + "/update");

}


// core 0  task(s)

void MotorTask(void *)
{
	const TickType_t xDelay = 50/ portTICK_PERIOD_MS; // 50ms task block to give time back
	podStates nPodState;
	// make sure nothing is moving when we power up
	podController->Stop();

	for(;;) {
		// check magnet
		if(bMagnetTriggered) {
			bMagnetTriggered = false;
			nPodState = podController->getShutterState();
			switch(nPodState) {
				case OPEN:
				case POD_ERROR:
					podController->Close();
					break;
				case CLOSED:
					podController->Open();
					break;
				default:
					// it's already moving ?
					break;
			}
		}
		// run motor if needed
		podController->Run();

		vTaskDelay(xDelay);
		taskYIELD();
	}
}

void PowerTask(void *)
{
	const TickType_t xDelay = 50/ portTICK_PERIOD_MS; // 50ms task block to give time back
	// set all interrupts
	// OC_ALARM
	attachInterrupt(OC_ALARM, overCurrentAlarm, FALLING);
	// MAIN_OC_ALARM
	attachInterrupt(MAIN_OC_ALARM, mainOverCurrentAlarm, FALLING);
	// read save port config
	globalPodConfig->LoadPowerConfig(powerConfig);
	// set port states
	if(podPowerController) {
		podPowerController->setPortState(DC1, powerConfig.bDc1On);
		podPowerController->setPortState(DC2, powerConfig.bDc2On);
		podPowerController->setPortState(PWM1, powerConfig.nPwm1Percent);
		podPowerController->setPortState(PWM2, powerConfig.nPwm2Percent);
		podPowerController->setPortState(USB_C, powerConfig.bUsbcOn);
	}

	for(;;) {
		// Check for over current alarm
		if(bOcTriggered) {
			bOcTriggered = false;
			chackAllDc();
		}
		if(bMainOcTriggered){
			bMainOcTriggered = false;
			if(podPowerController->checkAlert(INA_MAIN)) {
				// if the main OC is triggered we turn all DC port off.
				turnAllDcOff();
				// Also turn off motors
				podController->Stop();
			}
			if(podPowerController->checkAlert(INA_VMOT)) {
				podController->Stop();
			}
			if(podPowerController->checkAlert(INA_VMOT2)) {
				podController->Stop();
			}
		}

		vTaskDelay(xDelay);
		taskYIELD();
	}
}

void EnvTask(void *)
{
	const TickType_t xDelay = 50/ portTICK_PERIOD_MS; // 50ms task block to give time back

	humTempSensor = new HumTempSensor();
	podRainSensor = new RainSensor();

	for(;;) {
		if(humTempSensor->isPresent()) {
			humTempSensor->getTempAndHum(fTemperature, fHumidity);
		}
		if(podRainSensor->isPresentSideOne()) {
			rainSensorValuePf = podRainSensor->getValue();
			if(rainSensorValuePf > IT_S_RAINING) {
				if(podController->getShutterState() == OPEN) {
					podController->Close();
				}
			}
		}
		// FreeRTOS task management
		vTaskDelay(xDelay);
		taskYIELD();
	}
}

void chackAllDc()
{
	// check which INA260 triggered the OC interrupt
	// and turn power off on corrresponding port
	if(!podPowerController)
		return;

	if(podPowerController->checkAlert(INA_DC_1)) {
		podPowerController->setPortState(DC1, false);
	}
	if(podPowerController->checkAlert(INA_DC_2)) {
		podPowerController->setPortState(DC2, false);
	}
	if(podPowerController->checkAlert(INA_PWM1)) {
		podPowerController->setPortState(PWM1, false);
	}
	if(podPowerController->checkAlert(INA_PWM2)) {
		podPowerController->setPortState(PWM2, false);
	}
	if(podPowerController->checkAlert(INA_USB_C)) {
		podPowerController->setPortState(USB_C, false);
	}
	if(podPowerController->checkAlert(INA_BAT)) {
		podPowerController->setPortState(BAT_EN, false);
	}
}

void turnAllDcOff()
{
	if(!podPowerController)
		return;
	podPowerController->setPortState(DC1, false);
	podPowerController->setPortState(DC2, false);
	podPowerController->setPortState(PWM1, false);
	podPowerController->setPortState(PWM2, false);
	podPowerController->setPortState(USB_C, false);
	podPowerController->setPortState(BAT_EN, false);
}

// Interrup handlers

void IRAM_ATTR overCurrentAlarm()
{
	// re-read the pin
	if (digitalRead(OC_ALARM) == LOW) {
		bOcTriggered = true;
	}
}

void IRAM_ATTR mainOverCurrentAlarm()
{
	// re-read the pin
	if (digitalRead(MAIN_OC_ALARM) == LOW) {
		bMainOcTriggered = true;
	}
}


void configureWiFi(bool bDualMode)
{
	bool bWiFiAPOk = false;
	int nTimeout = 0;

	DBPrintln("========== Configuring WiFi ==========");
	globalPodConfig->LoadIpConfig(wifiClientIpConfig);
	globalPodConfig->LoadApConfig(wifiApConfig);
	globalPodConfig->LoadStaConfig(wifiClientConfig);
	if(wifiApConfig.sSSID.length() < 8) {
		globalPodConfig->setWifiDefault();
	}
	if(bDualMode) {
		// we run in dual mode AP + Client
		PodWiFi.mode(WIFI_AP_STA);
	}
	else {
		PodWiFi.mode(WIFI_AP);
	}
	// Start AP (aka Hotspot)
	if(wifiApConfig.sSSID.length()) {
		if(wifiApConfig.sSSID == "ImagingPod") {
			// add the serial number to it.
			String sNumber;
			globalPodConfig->getSerialNumber(sNumber);
			wifiApConfig.sSSID = "ImagingPod-"+sNumber;
			globalPodConfig->saveApConfig(wifiApConfig);
		}
		bWiFiAPOk = PodWiFi.softAP(wifiApConfig.sSSID.c_str(),
									wifiApConfig.sPassword.c_str(),
									wifiApConfig.nChannel);
	}

	if(bDualMode) {
		// connect to local WiFi if configured
		if(wifiClientConfig.sSSID.length() && wifiClientConfig.sSSID != ("NOT_CONFIGURED")) {
			PodWiFi.begin(wifiClientConfig.sSSID.c_str(), wifiClientConfig.sPassword.c_str());
			while (PodWiFi.status() != WL_CONNECTED) {
				DBPrintln("Waiting for WiFi");
				vTaskDelay(1000 / portTICK_PERIOD_MS);
				nTimeout++;
				if(nTimeout>20) { // 20 seconds should be plenty
					DBPrintln("========== Failed to connect to local wifi ==========");
					break;
				}
			}
		}
	}

	PodWiFi.setHostname(podHostname.c_str());
	DBPrintln("WiFi IP = " + IpAddress2String(WiFi.softAPIP()));
}

void onEvent(arduino_event_id_t event, arduino_event_info_t info)
{
  switch (event) {
    case ARDUINO_EVENT_ETH_START:
      DBPrintln("ETH Started");
      //set eth hostname here
      DBPrintln("esp32-eth0");
      break;
    case ARDUINO_EVENT_ETH_CONNECTED:
      DBPrintln("ETH Connected");
	  configureEthernet();
      break;
    case ARDUINO_EVENT_ETH_GOT_IP:
      DBPrintln("ETH Got IP: '" + String(esp_netif_get_desc(info.got_ip.esp_netif)) +"'");
      DBPrintln(ETH);
	  bRestartServers = true;
      break;
    case ARDUINO_EVENT_ETH_LOST_IP:
      DBPrintln("ETH Lost IP");
      break;
    case ARDUINO_EVENT_ETH_DISCONNECTED:
      DBPrintln("ETH Disconnected");
      break;
    case ARDUINO_EVENT_ETH_STOP:
      DBPrintln("ETH Stopped");
      break;
    default:
      break;
  }
}

bool initEthernetChip()
{
	DBPrintln("========== Init Ethernet ==========");
	Network.onEvent(onEvent);
	SPI.begin(ETH_SPI_SCK, ETH_SPI_MISO, ETH_SPI_MOSI);
	// W5500 configuration
	if(!ETH.begin(ETH_PHY_TYPE, ETH_PHY_ADDR, ETH_PHY_CS, ETH_PHY_IRQ, ETH_PHY_RST, SPI)) {
		DBPrintln("NO HARDWARE !!!");
		return false;
	}
	return true;
}

void configureEthernet()
{
	DBPrintln("========== Configuring Ethernet ==========");
	globalPodConfig->LoadIpConfig(ethernetClientIpConfig);
	initEthernet(ethernetClientIpConfig.bUseDHCP,
				ethernetClientIpConfig.ip,
				ethernetClientIpConfig.dns,
				ethernetClientIpConfig.gateway,
				ethernetClientIpConfig.netmask);
}


bool initEthernet(bool bUseDHCP, IPAddress ip, IPAddress dns, IPAddress gateway, IPAddress subnetMask)
{
	char macBuffer[20];
	bool bDhcpOk = false;
	int nTimeout = 0;

	PodEthernet.macAddress(MAC_Address);
	PodEthernet.setHostname(podHostname.c_str());

	DBPrintln("========== Setting IP config ==========");
	// try DHCP if set
	if(bUseDHCP) {
		bDhcpOk = PodEthernet.config(IPAddress(0, 0, 0, 0), IPAddress(0, 0, 0, 0), IPAddress(0, 0, 0, 0)); // all value set to the default 0 means use dhcp.
		if(bDhcpOk) {
			nTimeout = 0;
			while(PodEthernet.localIP() == IPAddress(0,0,0,0) ) {
				vTaskDelay(250 / portTICK_PERIOD_MS);
				nTimeout++;
				if(nTimeout == 120) { // 30 seconds timeout, 250ms per loop, 120 loops = 30 seconds
					break;
				}
			}
		}
	}
	else {
		PodEthernet.config(ip, gateway, subnetMask);
		PodEthernet.dnsIP(0,dns);
	}


	if(PodEthernet.localIP() == IPAddress(0,0,0,0)) {
			PodEthernet.config("192.168.0.10", "192.168.0.1", "255.255.255.0");
			PodEthernet.dnsIP(0,"1.1.1.1");
			vTaskDelay(250 / portTICK_PERIOD_MS);
	}
	// if we have Ethernet, make it the default interface.
	Network.setDefaultInterface(PodEthernet);
#ifdef DEBUG
	DBPrintln("========== Checking hardware status ==========");
	DBPrintln("W5500 Ok.");
	DBPrintln("W5500 IP = " + IpAddress2String(PodEthernet.localIP()));
	snprintf(macBuffer,20,"%02x:%02x:%02x:%02x:%02x:%02x",
		MAC_Address[0],
		MAC_Address[1],
		MAC_Address[2],
		MAC_Address[3],
		MAC_Address[4],
		MAC_Address[5]);
	DBPrintln("Dome MAC : " + String(macBuffer));
#endif
	return true;
}
