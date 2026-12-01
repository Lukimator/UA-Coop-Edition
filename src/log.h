#ifndef LOG_H_INCLUDED
#define LOG_H_INCLUDED

void ypa_log__ypa_general_log();
void ypa_log_out(const char *format, ...);

void init_d3dlog();
void log_d3dlog(const char *format, ...);

void init_dinputlog();

void sub_412038(const char *);

void log_d3d_fail(const char *title, const char *msg, unsigned int errID);


void log_dinputlog(const char *format, ...);
void log_dinput_error(const char *title, const char *msg, unsigned int msgid);

void log_netlog(const char *format, ...);
void log_install_crash_handler(); // COOP: write where the game crashed into the log
void log_main_alive();            // COOP: the main thread is alive (it pumps the window's events)

#endif // LOG_H_INCLUDED
