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
  SimpleKalmanFilter(double mea_e, double est_e, double q);
  double updateEstimate(double mea);
  void setMeasurementError(double mea_e);
  void setEstimateError(double est_e);
  void setProcessNoise(double q);
  double getKalmanGain();
  double getEstimateError();

private:
  double _err_measure;
  double _err_estimate;
  double _q;
  double _current_estimate;
  double _last_estimate ;
  double _kalman_gain;

};

#endif
