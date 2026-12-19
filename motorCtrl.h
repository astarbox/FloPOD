#include "esp32-hal-gpio.h"
//
// Pulsar Imaging Pod
// Motor and encoder control
// Copyright © 2026 AStarBox. All rights reserved.
//

#ifndef __MOT_ENC__
#define __MOT_ENC__
#include <PID_v1.h>

#include "config.h"
#include "encoder.h"

#define MIN_PWM_DUTY 300
#define FORWARD	1
#define REVERSE	0

enum MotorStates {M_STOPPED, M_RUNNING, M_CALIBRATING};
enum PodShutterState {PS_UNKNOWN, PS_CLOSED, PS_OPEN, PS_CLOSING, PS_OPENING};
enum MotorCalibrationSteps {CAL_NONE, CAL_FIRST_CLOSE,CAL_OPENING, CAL_FINISH_CLOSE, CAL_DONE};

class motorCtrl
{
public:
	motorCtrl();
	void 	Calibrate();
	void 	Open();
	void 	Close();
	void	Stop();
	void	Run();
	void 	getCalState(MotorCalibrationSteps &nCalState);
	void	getShutterState(PodShutterState &nPsState);
	void	OverCurrentStop();
	bool	bIsEncoderCalibrated();

	bool	isEncoder1Present();
	bool	isEncoder2Present();

	float	getEncoder1Position();
	float	getEncoder2Position();

#ifdef DEBUG
	void motorOpen(int newPWMDuty);
	void motorClose(int newPWMDuty);
#endif
private:
	void	motorMoveTo(float fPosition);
	bool	checkBoundaries(float dTarget, float dCurentPos, float dMargin);
	void	motorsOn();
	void	motorsOff();

	EncoderConfig m_EncoderConfig;
	MotorStates m_nMotorState = M_STOPPED;
	MotorCalibrationSteps m_CalsState = CAL_NONE;
	PodShutterState m_nPsState = PS_UNKNOWN;

	magEncoder *m_Encoder1;
	magEncoder *m_Encoder2;
	bool	m_encoder1Present = false;
	bool	m_encoder2Present = false;

	double	m_dEncoder1Value;
	double	m_dEncoder2Value;
	double	m_dTargetPosition;

	// these will need to be set once I can test on the real hardware.
	double m_dKp = 2.00;	// Proportional gain — how strongly the controller reacts to the current error
	double m_dKi = 5.00;	// Integral gain — how strongly it reacts to accumulated error over time
	double m_dKd = 1.00;	// Derivative gain — how strongly it reacts to the rate of error change

	double	m_dPidOutput = 0;
	PID 	*myPID1 = nullptr;
	PID 	*myPID2 = nullptr;

};

motorCtrl *PodMotorController = nullptr;

motorCtrl::motorCtrl()
{
	float fInitialPos;
	int i = 0;
	// init dir pin and led pwm pin
	ledcAttachChannel(MOT1_EN, PWM_FREQ, LEDC_TIMER_12_BIT, Motor1PwmChannel);
	ledcAttachChannel(MOT2_EN, PWM_FREQ, LEDC_TIMER_12_BIT, Motor2PwmChannel);
	ledcWriteChannel(Motor1PwmChannel, 0); // make sure we're not moving.
	ledcWriteChannel(Motor2PwmChannel, 0); // make sure we're not moving.
	m_nMotorState = M_STOPPED;
	if(globalPodConfig) {
		globalPodConfig->LoadEncoderConfig(m_EncoderConfig);
	}
#ifdef AMS_ENC
	m_Encoder1 = new magEncoder(AS5048_1_ADDRESS);
#else
	m_Encoder1 = new magEncoder(MLX1_ADDR);
#endif
	m_encoder1Present = m_Encoder1->isPresent();

#ifdef AMS_ENC
	m_Encoder2 = new magEncoder(AS5048_2_ADDRESS);
#else
	m_Encoder2 = new magEncoder(MLX2_ADDR);
#endif
	m_encoder2Present = m_Encoder2->isPresent();

	DBPrintln("Encoder object created");
	DBPrintln("m_Encoder1 is " + String(m_Encoder1->isPresent()?"Present":"Missing"));
	DBPrintln("m_Encoder2 is " + String(m_Encoder2->isPresent()?"Present":"Missing"));

	myPID1 = new PID(&m_dEncoder1Value, &m_dPidOutput, &m_dTargetPosition, m_dKp, m_dKi, m_dKd, DIRECT);
	myPID1->SetMode(AUTOMATIC);    // Enable PID
	myPID1->SetOutputLimits(-4095, 4095); // Limit output to -4095 to 4095 as it's the PWM ratio for 12 bits

	// read encoder
	if(m_encoder1Present)
		fInitialPos = m_Encoder1->getAngle();
/*
	// compare with open/close position
	if(checkBoundaries(m_EncoderConfig.closeAngle, fInitialPos, 0.1)) {
		// we're closed, do nothing
	}
	else if(checkBoundaries(m_EncoderConfig.openAngle, fInitialPos, 0.1)) {
		// we're open .. should we close ?
	}
	else {
		// we're in lala-land.. close
		Close();
	}
*/
	// enable motors power
	digitalWrite(MOTORS_EN, HIGH);
}

void motorCtrl::Calibrate()
{

	if(m_CalsState == CAL_NONE && m_nMotorState == M_STOPPED) {
		// set speed to 10%
		myPID1->SetOutputLimits(-25, 25);
		m_nMotorState = M_CALIBRATING;
		// close
		m_CalsState = CAL_FIRST_CLOSE;
		Close();
	}
	else if (m_CalsState == CAL_FIRST_CLOSE && m_nMotorState == M_STOPPED) {
		// we just hit the close position.
		// store closed value of encoder
		m_EncoderConfig.closeAngle = m_Encoder1->getAngle();
		// open
		m_CalsState = CAL_OPENING;
		Open();
		// else we're still closing.
	}
	else if (m_CalsState == CAL_OPENING && m_nMotorState == M_STOPPED) {
		// we just hit the open position.
		// store closed value of encoder
		m_EncoderConfig.openAngle = m_Encoder1->getAngle();
		// open
		m_CalsState = CAL_FINISH_CLOSE;
		Open();
		// else we're still opening.
	}
	else if (m_CalsState == CAL_FINISH_CLOSE && m_nMotorState == M_STOPPED) {
		// we just hit the close position.
		Stop();
		m_CalsState = CAL_DONE;
		m_EncoderConfig.bIsCalibrated = true;
		if(globalPodConfig) {
			globalPodConfig->saveEncoderConfig(m_EncoderConfig);
		}
		myPID1->SetOutputLimits(-255, 255);
		// else we're still closinf.
	}
}


void motorCtrl::Open()
{
	// set direction
	// move to calibrated open position
	motorMoveTo(m_EncoderConfig.openAngle);
	m_nMotorState = M_RUNNING;
	m_nPsState = PS_OPENING;

}

void motorCtrl::Close()
{
	// set direction
	// move to calibrated close position
	motorMoveTo(m_EncoderConfig.closeAngle);
	m_nMotorState = M_RUNNING;
	m_nPsState = PS_CLOSING;
}

void motorCtrl::Stop()
{
	ledcWriteChannel(Motor1PwmChannel, 0); // make sure we're not moving.
	ledcWriteChannel(Motor2PwmChannel, 0); // make sure we're not moving.
	motorsOff();
	m_nMotorState = M_STOPPED;
}

void motorCtrl::Run()
{
	uint32_t newPWMDuty = 0;

	// we might need 2 PIDs as we have 2 encoder moving
	// in opposite direction that might need different update
	// if the encoder show one moving slower that the other

	if(m_nMotorState == M_STOPPED)
		return;

	m_dEncoder1Value = m_Encoder1->getAngle();
	m_dEncoder2Value = m_Encoder2->getAngle();
	myPID1->Compute();

	DBPrintln("m_dTargetPosition=" + String(m_dTargetPosition) +
						" m_dEncoder1Value="   + String(m_dEncoder1Value)   +
						" m_dPidOutput="  + String(m_dPidOutput));

	// are we at the target position ?
	// Yes -> stop motor PWM
	if (checkBoundaries(m_dTargetPosition, m_dEncoder1Value, 0.1)) {
		Stop();
		switch(m_nPsState) {
			case PS_OPENING:
				m_nPsState = PS_OPEN;
				break;
			case PS_CLOSING:
				m_nPsState = PS_CLOSED;
				break;
			default:
				m_nPsState = PS_UNKNOWN;
		}
	}
	// No -> set motor ouput to new duty cycke
	else {
		newPWMDuty = uint32_t(fabs(m_dPidOutput));
		DBPrintln("newPWMDuty = " + String(newPWMDuty));

		// ignore tiny outputs that just cause jitter
		if (newPWMDuty < MIN_PWM_DUTY) {
				newPWMDuty = 0;
		}
		if(m_dPidOutput<0) {
			// set directiobn to reverse
			digitalWrite(MOT1_PH, REVERSE);
			digitalWrite(MOT2_PH, REVERSE);
		}
		else {
			// set directiobn to forward
			digitalWrite(MOT1_PH, FORWARD);
			digitalWrite(MOT2_PH, FORWARD);
		}
		ledcWriteChannel(Motor1PwmChannel, newPWMDuty);
		ledcWriteChannel(Motor2PwmChannel, newPWMDuty);
	}
}

void motorCtrl::getCalState(MotorCalibrationSteps &nCalState)
{
	// get current position in degree as well as podStates;
	nCalState = m_CalsState;
}

void motorCtrl::getShutterState(PodShutterState &nPsState)
{
	nPsState = m_nPsState;
}

void motorCtrl::OverCurrentStop()
{
		ledcWriteChannel(Motor1PwmChannel, 0); // Motor is stalling, stop everyting
		ledcWriteChannel(Motor2PwmChannel, 0); // Motor is stalling, stop everyting
		m_nMotorState = M_STOPPED;
}

bool motorCtrl::isEncoder1Present()
{
	return m_encoder1Present;
}

bool motorCtrl::isEncoder2Present()
{
	return m_encoder2Present;
}

float motorCtrl::getEncoder1Position()
{
	float fAngle=0;
	if(m_encoder1Present)
		fAngle = m_Encoder1->getAngle();

	return fAngle;
}

float motorCtrl::getEncoder2Position()
{
	float fAngle=0;
	if(m_encoder2Present)
		fAngle = m_Encoder2->getAngle();

	return fAngle;
}


bool motorCtrl::bIsEncoderCalibrated()
{
	return m_EncoderConfig.bIsCalibrated;
}

void motorCtrl::motorMoveTo(float dPosition)
{
	m_dTargetPosition = dPosition;
	motorsOn();
}

bool motorCtrl::checkBoundaries(float fTarget, float fCurentPos, float fMargin)
{
	int highMark;
	int lowMark;
	int roundedTarget;

	highMark = int((fCurentPos+fMargin) * 100);
	lowMark = int((fCurentPos-fMargin) * 100);
	roundedTarget = int((fTarget) * 100);

	if (roundedTarget > lowMark && roundedTarget <= highMark) {
		return true;
	}

	return false;
}

void motorCtrl::motorsOn()
{
    digitalWrite(MOT1_SLEEP, HIGH);
    digitalWrite(MOT2_SLEEP, HIGH);
}

void motorCtrl::motorsOff()
{
    digitalWrite(MOT1_SLEEP, LOW);
    digitalWrite(MOT2_SLEEP, LOW);
}


#ifdef DEBUG
void motorCtrl::motorOpen(int newPWMDuty)
{
	// set directiobn to forward
	motorsOn();
	digitalWrite(MOT1_PH, FORWARD);
	digitalWrite(MOT2_PH, FORWARD);
	digitalWrite(MOT1_EN, HIGH);
	digitalWrite(MOT2_EN, HIGH);
	//ledcWriteChannel(Motor1PwmChannel, newPWMDuty);
	//ledcWriteChannel(Motor2PwmChannel, newPWMDuty);
}

void motorCtrl::motorClose(int newPWMDuty)
{
	// set directiobn to reverse
	motorsOn();
	digitalWrite(MOT1_PH, REVERSE);
	digitalWrite(MOT2_PH, REVERSE);
	digitalWrite(MOT1_EN, HIGH);
	digitalWrite(MOT2_EN, HIGH);

	//ledcWriteChannel(Motor1PwmChannel, newPWMDuty);
	//ledcWriteChannel(Motor2PwmChannel, newPWMDuty);
}
#endif

#endif