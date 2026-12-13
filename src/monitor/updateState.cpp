#include "nginxwatch.hpp"

// Applies one round's result. DOWN after failsNeeded consecutive unhealthy rounds;
// RECOVERED on the first healthy round after DOWN. Never repeats an event.
Event updateState(State& st, bool healthy, int failsNeeded) {
  if (healthy) {
    st.fails = 0;
    if (st.isDown) {
      st.isDown = false;
      return Event::Recovered;  // downSince is kept for the recovery message
    }
    st.downSince = 0;
    return Event::None;
  }
  if (st.fails == 0 && !st.isDown) st.downSince = std::time(nullptr);
  if (st.fails < failsNeeded) ++st.fails;
  if (!st.isDown && st.fails >= failsNeeded) {
    st.isDown = true;
    return Event::WentDown;
  }
  return Event::None;
}
