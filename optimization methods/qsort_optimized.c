#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#define UNLIMIT
#define MAXARRAY 60000  /* this number, if too large, will cause a seg. fault!! */
#define UNROLL_FACTOR 4 /* Number of iterations to unroll */

struct my3DVertexStruct {
    double distance; /* Put double first for better alignment */
    int x, y, z;
};

int compare(const void *elem1, const void *elem2) {
    /* D = [(x1 - x2)^2 + (y1 - y2)^2 + (z1 - z2)^2]^(1/2) */
    /* sort based on distances from the origin... */
    double distance1, distance2;
    distance1 = ((struct my3DVertexStruct *)elem1)->distance;
    distance2 = ((struct my3DVertexStruct *)elem2)->distance;
    return (distance1 > distance2) ? 1 : ((distance1 == distance2) ? 0 : -1);
}

int main(int argc, char *argv[]) {
    struct my3DVertexStruct array[MAXARRAY];
    FILE *fp;
    int i, count = 0;
    int x, y, z;

    if (argc < 2) {
        fprintf(stderr, "Usage: qsort_large <file>\n");
        exit(-1);
    } else {
        fp = fopen(argv[1], "r");

        /* Main data reading loop with unrolling */
        while (count <= MAXARRAY - UNROLL_FACTOR) {
            int can_process = 1;
            int x_vals[UNROLL_FACTOR], y_vals[UNROLL_FACTOR], z_vals[UNROLL_FACTOR];

            /* Read UNROLL_FACTOR sets of coordinates */
            for (i = 0; i < UNROLL_FACTOR; i++) {
                if ((fscanf(fp, "%d", &x_vals[i]) != 1) || (fscanf(fp, "%d", &y_vals[i]) != 1) ||
                    (fscanf(fp, "%d", &z_vals[i]) != 1)) {
                    can_process = 0;
                    break;
                }
            }

            if (!can_process)
                break;

            /* Process UNROLL_FACTOR points at once */
            for (i = 0; i < UNROLL_FACTOR; i++) {
                array[count + i].x = x_vals[i];
                array[count + i].y = y_vals[i];
                array[count + i].z = z_vals[i];
                /* Avoid pow() and use direct multiplication */
                array[count + i].distance = sqrt(x_vals[i] * x_vals[i] + y_vals[i] * y_vals[i] + z_vals[i] * z_vals[i]);
            }

            count += UNROLL_FACTOR;
        }

        /* Handle remaining elements (less than UNROLL_FACTOR) */
        while ((fscanf(fp, "%d", &x) == 1) && (fscanf(fp, "%d", &y) == 1) && (fscanf(fp, "%d", &z) == 1) &&
               (count < MAXARRAY)) {

            array[count].x = x;
            array[count].y = y;
            array[count].z = z;
            array[count].distance = sqrt(x * x + y * y + z * z);
            count++;
        }

        fclose(fp);
    }

    printf("\nSorting %d vectors based on distance from the origin.\n\n", count);
    qsort(array, count, sizeof(struct my3DVertexStruct), compare);

    for (i = 0; i < count; i++)
        printf("%d %d %d\n", array[i].x, array[i].y, array[i].z);

    return 0;
}