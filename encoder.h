//
// Pulsar Imaging Pod
// magnetic encoder control
// Copyright © 2026 AStarBox. All rights reserved.
//

#ifndef __MAG_ENC__
#define __MAG_ENC__
#include <math.h>
#include "config.h"

#ifdef AMS_ENC
#include "ams_as5048b.h"
#else
#include <7Semi_MLX90393.h>
#endif

#include "SimpleKalmanFilter.h"

class magEncoder {

public:
    magEncoder(uint8_t nAddresse);
    ~magEncoder();

    float   getAngle();
    bool    isPresent();
private:

	// SimpleKalmanFilter *encKalmanFilter;
#ifdef AMS_ENC
#pragma message "Using AMS_AS5048B"
	AMS_AS5048B *mag;
#else
#pragma message "Using MLX90393"
    MLX90393_7Semi *mag;
#endif
    bool    m_bSensorPresent;
};

magEncoder::magEncoder(uint8_t nAddresse)
{
    float angle;
    int i =0;

    m_bSensorPresent = true;
#ifdef AMS_ENC
    mag = new AMS_AS5048B(nAddresse);
	mag->begin();
	DBPrintln("AMS AS5048B  diag register = " + String(mag->getDiagReg()));
	if(mag->getDiagReg() == 255) {
		m_bSensorPresent = false;
	}
#else
    float x, y, z;
    mag = new MLX90393_7Semi();

    if (!mag->begin(nAddresse, Wire, 100000)) {
        m_bSensorPresent = false;
        mag = nullptr;
        return;
    }
    // set gain, 0 for now
    mag->setGain(MLX90393_GAIN_0);
    // set resolution on x, y and z
    mag->setResolution(  MLX90393_RES_19BIT,
                        MLX90393_RES_19BIT,
                        MLX90393_RES_19BIT);


    mag->setFilter(MLX90393_FILTER_7);
    mag->setOSR(MLX90393_OSR_3);
    // disable Z axis
    mag->enableSeriesZ(false);
    // enable temperature compensation => need to read datasheet
    // mag->setTemperatureCompensation(true);
    // mag->setSensitivityFactorTC(1);

    // set offset => need to read datasheet
    // mag->setOffset(x,y,z);

#endif
/*
	encKalmanFilter = new SimpleKalmanFilter(1, 1, 0.1);

    for(i=0; i<10; i++){
#ifdef AMS_ENC
		encKalmanFilter->updateEstimate(mag->angleR(U_DEG));
#else
        mag->readMag(x, y, z);
        angle = atan2(y,x);
        encKalmanFilter->updateEstimate(angle);
#endif

    }
*/

}

float magEncoder::getAngle()
{
    float encoderValue;
    float filteredAngle;
    float angle = 0.0f;

    if(m_bSensorPresent) {
#ifdef AMS_ENC
        angle = mag->angleR(U_DEG);
        // filteredAngle = encKalmanFilter->updateEstimate(mag->angleR(U_DEG));
#else
        float x,y,z;
        mag->readMag(x, y, z);
        angle = atan2(y,x);
        // filteredAngle = encKalmanFilter->updateEstimate(angle);
#endif
    }

    // return filteredAngle;
    return angle;
}

bool magEncoder::isPresent()
{
    return m_bSensorPresent;
}
#endif // __MAG_ENC__