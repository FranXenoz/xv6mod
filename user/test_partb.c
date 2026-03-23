#include "kernel/types.h"
#include "user/user.h"

int main(void){
	int pid = fork();
	if(pid==0){
	//in child
	printf("Child: My parent is: %d (Using getppid())\n", getppid() );
	printf("Child: I have %d kids (Using getnumchild())\n", getnumchild() );
	exit(0);
	}
	else{
	//in parent
	wait(0);
	printf("Parent: Child has finished\n");
	printf("Parent: I have %d children (Expected 0)\n", getnumchild() );	
	}
 exit(0);
}
