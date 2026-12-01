#include <stdio.h>

int main()
{
  int n, i;
  int count = 0;
  while (1){
    count++;
    printf("[%d] number? ", count);
    scanf("%d", &n);
    printf("%d * 2 = %d\n", n, n*2);

    for (i = 0; i < 300; i++){
      printf("a");
    }
    printf("\n");
  }

  return 0;
}
