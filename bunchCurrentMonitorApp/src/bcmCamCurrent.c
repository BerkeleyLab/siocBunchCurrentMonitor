#include <epicsStdioRedirect.h>
#include <registryFunction.h>
#include <epicsExport.h>
#include <dbAccess.h>
#include <aSubRecord.h>

/*
 *   A      float array    ADC values
 *   B      double         Cam 1 scale factor ("ESLO")
 *   C      double         Cam 2 scale factor
 *   D      long           Cam 1 bucket number
 *   E      long           Cam 2 bucket number
 *   VALA   double         Cam 1 current
 *   VALB   double         Cam 2 current
 */
static long
bcmCamCurrentInitialize(struct aSubRecord *pasub)
{
    if (pasub->noa <= 1) {
        printf("NOA=%d -- too small\n", pasub->noa);
        return -1;
    }
    if (pasub->fta != DBF_FLOAT) {
        printf("FTA != FLOAT\n");
        return -1;
    }
    if ((pasub->nob != 1)
     || (pasub->noc != 1)
     || (pasub->nod != 1)
     || (pasub->noe != 1)
     || (pasub->nova != 1)
     || (pasub->novb != 1)) {
        printf("Bad scalar input/output size\n");
        return -1;
    }
    if ((pasub->ftb != DBF_DOUBLE)
     || (pasub->ftc != DBF_DOUBLE)
     || (pasub->ftd != DBF_LONG)
     || (pasub->fte != DBF_LONG)
     || (pasub->ftva != DBF_DOUBLE)
     || (pasub->ftvb != DBF_DOUBLE)) {
        printf("Bad scaler input/output type\n");
        return -1;
    }
    return 0;
}

static long
bcmCamCurrent(struct aSubRecord *pasub)
{
    int i;
    double eslo;

    /* 
     * Update cam bucket 1
     */
    eslo = *(double *)pasub->b;
    i = *(long *)pasub->d - 1;
    *(double *)pasub->vala = *((float *)pasub->a + i) * eslo;

    /*
     * Update cam bucket 2
     */
    eslo = *(double *)pasub->c;
    i = *(long *)pasub->e - 1;
    *(double *)pasub->valb = *((float *)pasub->a + i) * eslo;

    return 0;
}
epicsRegisterFunction(bcmCamCurrentInitialize);
epicsRegisterFunction(bcmCamCurrent);
