#pragma once
#include <../../libtwl7/include/libtwl/sio/sioRtc.h>

void rtc_init();
void rtc_readDateTime(rtc_datetime_t* dateTime);

/// @brief Asks the ARM7 for the date and time without waiting for it.
///        Call from one thread only, the one that calls rtc_pollDateTimeAsync.
/// @return False when another thread is reading the clock; ask again later.
bool rtc_requestDateTimeAsync();

/// @brief Collects the answer to rtc_requestDateTimeAsync once it is in.
/// @return True and the date and time once the answer is in, or false until then.
bool rtc_pollDateTimeAsync(rtc_datetime_t* dateTime);
