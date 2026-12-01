#include <stdint.h>
#include <time.h>

static int leap_year(int year)
{
    return year%4==0 && (year%100!=0 || year%400==0);
}

/* The SDK declares this POSIX function, but the app runtime does not export it. */
struct tm *gmtime_r(const time_t *timestamp,struct tm *result)
{
    static const int month_days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    int64_t seconds=(int64_t)*timestamp;
    if(seconds < INT64_C(-62135596800) || seconds > INT64_C(253402300799))return NULL;
    int64_t day=seconds/86400;
    int remainder=(int)(seconds%86400);
    if(remainder<0){--day;remainder+=86400;}
    int weekday=(int)((day+4)%7);
    if(weekday<0)weekday+=7;

    int year=1970;
    while(day<0)day+=365+leap_year(--year);
    while(day>=365+leap_year(year))day-=365+leap_year(year++);
    int year_day=(int)day;
    int month=0;
    for(;month<11;month++){
        int length=month_days[month]+(month==1 && leap_year(year));
        if(day<length)break;
        day-=length;
    }

    *result=(struct tm){0};
    result->tm_sec=remainder%60;
    result->tm_min=remainder/60%60;
    result->tm_hour=remainder/3600;
    result->tm_mday=(int)day+1;
    result->tm_mon=month;
    result->tm_year=year-1900;
    result->tm_wday=weekday;
    result->tm_yday=year_day;
    return result;
}
