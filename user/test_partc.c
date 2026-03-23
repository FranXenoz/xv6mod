#include "kernel/types.h"
#include "user/user.h"

int main(void)
{
	int counti = getsyscount();
	getpid(); getpid(); getpid(); getpid(); getpid(); getpid(); getpid(); getpid(); getpid();
	int countf = getsyscount();
	printf("Initial: %d, Final: %d\n", counti, countf);
	if(countf>counti){
		printf("Success: Count increased :)\n");
	}
	else{
		printf("Failure: Count stayed the same :(\n"); 
	}
	exit(0);
}
