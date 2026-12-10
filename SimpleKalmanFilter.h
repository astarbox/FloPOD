/*
 * SimpleKalmanFilter - a Kalman Filter implementation for single variable models.
 * Created by Denys Sene, January, 1, 2017.
 * Released under MIT License - see LICENSE file for details.
 */

#ifndef SimpleKalmanFilter_h
#define SimpleKalmanFilter_h

#include <math.h>

class SimpleKalmanFilter
{

public:
  SimpleKalmanFilter(float mea_e, float est_e, float q);
  float updateEstimate(float mea);
  void setMeasurementError(float mea_e);
  void setEstimateError(float est_e);
  void setProcessNoise(float q);
  float getKalmanGain();
  float getEstimateError();

private:
  float _err_measure;
  float _err_estimate;
  float _q;
  float _current_estimate;
  float _last_estimate ;
  float _kalman_gain;

};

SimpleKalmanFilter::SimpleKalmanFilter(float mea_e, float est_e, float q)
{
	_current_estimate = 0;
	_last_estimate = 0;
	_kalman_gain = 0;

	_err_measure=mea_e;
	_err_estimate=est_e;
	_q = q;
}

float SimpleKalmanFilter::updateEstimate(float mea)
{
	_kalman_gain = _err_estimate/(_err_estimate + _err_measure);
	_current_estimate = _last_estimate + _kalman_gain * (mea - _last_estimate);
	_err_estimate =  (1.0 - _kalman_gain)*_err_estimate + fabs(_last_estimate-_current_estimate)*_q;
	_last_estimate=_current_estimate;

	return _current_estimate;
}

void SimpleKalmanFilter::setMeasurementError(float mea_e)
{
	_err_measure=mea_e;
}

void SimpleKalmanFilter::setEstimateError(float est_e)
{
	_err_estimate=est_e;
}

void SimpleKalmanFilter::setProcessNoise(float q)
{
	_q=q;
}

float SimpleKalmanFilter::getKalmanGain() {
	return _kalman_gain;
}

float SimpleKalmanFilter::getEstimateError() {
	return _err_estimate;
}

#endif
