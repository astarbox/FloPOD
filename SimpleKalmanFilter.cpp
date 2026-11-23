/*
 * SimpleKalmanFilter - a Kalman Filter implementation for single variable models.
 * Created by Denys Sene, January, 1, 2017.
 * Released under MIT License - see LICENSE file for details.
 */


#include "SimpleKalmanFilter.h"

SimpleKalmanFilter::SimpleKalmanFilter(double mea_e, double est_e, double q)
{
	_current_estimate = 0;
	_last_estimate = 0;
	_kalman_gain = 0;

	_err_measure=mea_e;
	_err_estimate=est_e;
	_q = q;
}

double SimpleKalmanFilter::updateEstimate(double mea)
{
	_kalman_gain = _err_estimate/(_err_estimate + _err_measure);
	_current_estimate = _last_estimate + _kalman_gain * (mea - _last_estimate);
	_err_estimate =  (1.0 - _kalman_gain)*_err_estimate + fabs(_last_estimate-_current_estimate)*_q;
	_last_estimate=_current_estimate;

	return _current_estimate;
}

void SimpleKalmanFilter::setMeasurementError(double mea_e)
{
	_err_measure=mea_e;
}

void SimpleKalmanFilter::setEstimateError(double est_e)
{
	_err_estimate=est_e;
}

void SimpleKalmanFilter::setProcessNoise(double q)
{
	_q=q;
}

double SimpleKalmanFilter::getKalmanGain() {
	return _kalman_gain;
}

double SimpleKalmanFilter::getEstimateError() {
	return _err_estimate;
}
