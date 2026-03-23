#include "kernel/types.h"
#include "user/user.h"

int main(void)
{
int std_pid = getpid();
int my_pid = getpid2();
printf("Standard getpid: %d\n", std_pid);
printf("My getpid2: %d\n", my_pid);
if(std_pid==my_pid){
printf("Success: PIDs match.\n");
}
else{
printf("Failure: PIDs do not match.\n");
}
exit(0);
}




