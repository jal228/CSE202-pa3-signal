#include <stdio.h>
#include <sys/types.h> 
#include <sys/stat.h>
#include <unistd.h> 
#include <stdlib.h>
#include <signal.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
#include <time.h>

char signame[32][10];  /* array to hold signal names */
/* function to initialize the array of signal names */
void initialize_signals();

/* Wrapper functions for system calls */
void unix_error(const char *msg);
pid_t Fork();
pid_t Wait(int *status);
pid_t Waitpid(pid_t pid, int *status, int options);
int Sigqueue(pid_t pid, int signum, union sigval value);
int Sigemptyset(sigset_t *set);
int Sigfillset(sigset_t *set);
int Sigaction(int signum, const struct sigaction *new_act, struct sigaction *old_act);
int Sigprocmask(int how, const sigset_t *set, sigset_t *oldset);
ssize_t Write(int d, const void *buffer, size_t nbytes);
typedef void handler_t(int, siginfo_t *, void *);  /* SA_SIGINFO-style handler */
handler_t *Signal(int signum, handler_t *handler);
volatile sig_atomic_t total = 0;     
volatile sig_atomic_t received = 0;  
void append_num(char *s, long v);    

/* Signal Handler */
void signal_handler(int sig, siginfo_t *value, void *ucontext){
    /* Async-signal-safe guidelines followed:
     * G0 Keep it simple: print, update the globals, send one signal back.
     * G1 Only async-signal-safe functions: write, getpid, sigqueue, strcpy,
     *    strcat and strlen are all on the signal-safety(7) list. No printf.
     *    Each line is built in a local buffer and sent with one write().
     * G2 errno is saved at the start and restored at the end.
     * G3 Signal() blocks ALL signals while this handler runs, so nothing can
     *    interrupt the updates to total and received.
     * G4 total and received are declared volatile.
     * G5 total and received are sig_atomic_t.
     */
  int olderrno = errno;
  char msg[128];
  int val = value->si_value.sival_int;
  (void)ucontext;  //unused

  if (sig == SIGUSR1) {   //in a child 
    strcpy(msg, "Child process caught SIGUSR1 with the value ");
    append_num(msg, val);
    strcat(msg, "\n");
    Write(STDOUT_FILENO, msg, strlen(msg));
  } else {                //in parent
    pid_t child = value->si_pid;
    union sigval reply;

    strcpy(msg, "Parent process caught ");
    strcat(msg, signame[sig]);
    strcat(msg, " with the value ");
    append_num(msg, val);
    strcat(msg, "\n");
    Write(STDOUT_FILENO, msg, strlen(msg));

    strcpy(msg, "Parent process ");
    append_num(msg, getpid());
    strcat(msg, " sending SIGUSR1 to the child process ");
    append_num(msg, child);
    strcat(msg, " with the value ");
    append_num(msg, val * 3);
    strcat(msg, "\n");
    Write(STDOUT_FILENO, msg, strlen(msg));

    total += val;
    received++;
    reply.sival_int = val * 3;
    sigqueue(child, SIGUSR1, reply);
  }

  errno = olderrno;
}

// main function
int main() {
  sigset_t mask_all, prev_mask;
  int i, status;
  pid_t pid;

  setvbuf(stdout, NULL, _IONBF, 0);  //no buffering, so fork() doesn't copy unprinted output
  initialize_signals();

  printf("Parent process %d installing signal handlers\n", getpid());
  for (i = 1; i < 32; i++) {
    if (i != SIGKILL && i != SIGSTOP && i != SIGCHLD)
      Signal(i, signal_handler);
  }

  //block all signal,  only let them in inside sigsuspend
  Sigfillset(&mask_all);
  Sigprocmask(SIG_BLOCK, &mask_all, &prev_mask);

  for (i = 0; i < NUMCHILDREN; i++) {
    pid = Fork();
    if (pid == 0) {  //child 
      int sig;
      union sigval sv;

      srand(time(NULL) ^ getpid());
      do {
        sig = rand() % 31 + 1;
      } while (sig == SIGUSR1 || sig == SIGSTOP || sig == SIGKILL || sig == SIGCHLD);

      printf("Child process %d sending %s to the parent process with the value %d\n", getpid(), signame[sig], i * 20);
      sv.sival_int = i * 20;
      Sigqueue(getppid(), sig, sv);

      sigsuspend(&prev_mask);  //pause until SIGUSR1 arrives 
      exit(0);
    }

    //parent, wait for childs signal before making the next child bc two of same signal would merge into one
    while (received < i + 1)
      sigsuspend(&prev_mask);
  }
  Sigprocmask(SIG_SETMASK, &prev_mask, NULL);

  for (i = 0; i < NUMCHILDREN; i++) {
    pid = Wait(&status);
    if (WIFEXITED(status))
      printf("Child process %d terminated normally with exit status %d\n", pid, WEXITSTATUS(status));
    else
      printf("Child process %d terminated abnormally\n", pid);
  }

  printf("Parent process %d received a total of %d\n", getpid(), total);
  return 0;
}
void initialize_signals(){
  strcpy(signame[0],  "UNUSED");     // Unused
  strcpy(signame[1],  "SIGHUP");     // Hangup (POSIX)
  strcpy(signame[2],  "SIGINT");     // Interrupt (ANSI)
  strcpy(signame[3],  "SIGQUIT");    // Quit (POSIX)
  strcpy(signame[4],  "SIGILL");     // Illegal instruction (ANSI)
  strcpy(signame[5],  "SIGTRAP");    // Trace trap (POSIX)
  strcpy(signame[6],  "SIGIOT");     // IO trap (4.2 BSD); SIGABRT - Abort (ANSI)
  strcpy(signame[7],  "SIGBUS");     // BUS error
  strcpy(signame[8],  "SIGFPE");     // Floating-point exception (ANSI)
  strcpy(signame[9],  "SIGKILL");    // Kill, unblockable (POSIX)
  strcpy(signame[10], "SIGUSR1");    // User-defined signal 1 (POSIX)
  strcpy(signame[11], "SIGSEGV");    // Segmentation violation (ANSI)
  strcpy(signame[12], "SIGUSR2");    // User-defined signal 2 (POSIX)
  strcpy(signame[13], "SIGPIPE");    // Broken pipe (POSIX)
  strcpy(signame[14], "SIGALRM");    // Alarm clock (POSIX)
  strcpy(signame[15], "SIGTERM");    // Termination (ANSI)
  strcpy(signame[16], "SIGSTKFLT");  // Stack fault
  strcpy(signame[17], "SIGCHLD");    // Child status changed (POSIX); SIGCLD (System V)
  strcpy(signame[18], "SIGCONT");    // Continue (POSIX)
  strcpy(signame[19], "SIGSTOP");    // Stop, unblockable (POSIX)
  strcpy(signame[20], "SIGTSTP");    // Keyboard stop (POSIX)
  strcpy(signame[21], "SIGTTIN");    // Background read from tty (POSIX)
  strcpy(signame[22], "SIGTTOU");    // Background write to tty (POSIX)
  strcpy(signame[23], "SIGURG");     // Urgent condition on socket (4.2 BSD)
  strcpy(signame[24], "SIGXCPU");     // CPU limit exceeded (4.2 BSD)
  strcpy(signame[25], "SIGXFSZ");    // File size limit exceeded (4.2 BSD)
  strcpy(signame[26], "SIGVTALRM");  // Virtual alarm clock (4.2 BSD)
  strcpy(signame[27], "SIGPROF");    // Profiling alarm clock (4.2 BSD)
  strcpy(signame[28], "SIGWINCH");   // Window size change (4.3 BSD, Sun)
  strcpy(signame[29], "SIGIO");      // I/O possible (4.2 BSD); Pollable event (System V)
  strcpy(signame[30], "SIGPWR");     // Power failure restart (System V)
  strcpy(signame[31], "SIGSYS");     // Bad system call
}

void unix_error(const char *msg) {
  fprintf(stderr, "%s: %s\n", msg, strerror(errno));
  exit(1);
}

pid_t Fork() {
  pid_t pid = fork();
  if (pid < 0) unix_error("fork error");
  return pid;
}

pid_t Wait(int *status) {
  pid_t pid = wait(status);
  if (pid < 0) unix_error("wait error");
  return pid;
}

pid_t Waitpid(pid_t pid, int *status, int options) {
  pid_t rc = waitpid(pid, status, options);
  if (rc < 0) unix_error("waitpid error");
  return rc;
}

int Sigqueue(pid_t pid, int signum, union sigval value) {
  int rc = sigqueue(pid, signum, value);
  if (rc < 0) unix_error("sigqueue error");
  return rc;
}

int Sigemptyset(sigset_t *set) {
  int rc = sigemptyset(set);
  if (rc < 0) unix_error("sigemptyset error");
  return rc;
}

int Sigfillset(sigset_t *set) {
  int rc = sigfillset(set);
  if (rc < 0) unix_error("sigfillset error");
  return rc;
}

int Sigaction(int signum, const struct sigaction *new_act, struct sigaction *old_act) {
  int rc = sigaction(signum, new_act, old_act);
  if (rc < 0) unix_error("sigaction error");
  return rc;
}

int Sigprocmask(int how, const sigset_t *set, sigset_t *oldset) {
  int rc = sigprocmask(how, set, oldset);
  if (rc < 0) unix_error("sigprocmask error");
  return rc;
}

//used inside  handler, calls _exit instead of unix_error
ssize_t Write(int d, const void *buffer, size_t nbytes) {
  ssize_t n = write(d, buffer, nbytes);
  if (n < 0) _exit(1);
  return n;
}

handler_t *Signal(int signum, handler_t *handler) {
  struct sigaction action, old_action;
  action.sa_sigaction = handler;
  Sigfillset(&action.sa_mask);               //block all signals during the handler
  action.sa_flags = SA_SIGINFO | SA_RESTART;
  Sigaction(signum, &action, &old_action);
  return old_action.sa_sigaction;
}

//async-signal-safe, adds  digits of v (v >= 0) to end of string s
void append_num(char *s, long v) {
  char digits[20];
  int n = 0;
  s += strlen(s);
  do {
    digits[n++] = '0' + v % 10;
    v /= 10;
  } while (v > 0);
  while (n > 0)
    *s++ = digits[--n];
  *s = '\0';
}