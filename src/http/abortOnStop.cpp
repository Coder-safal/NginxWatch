#include "nginxwatch.hpp"

// libcurl progress callback: a nonzero return aborts the transfer once shutdown is requested.
int abortOnStop(void*, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  return stopRequested ? 1 : 0;
}
