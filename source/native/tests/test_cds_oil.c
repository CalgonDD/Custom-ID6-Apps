/* The car's own oil temperature from iDrive's car data (issue 68): what is read from the text, and when it is used. */
#include <assert.h>
#include <stdio.h>
#include "../src/cds_oil.h"

int main(void)
{
    double c = 0;
    assert(cds_oil_celsius("{\"temperature\":{\"engine\":97,\"oil\":101}}", &c) && c == 101);
    assert(cds_oil_celsius("{\"temperature\":{\"oil\":-7.5,\"engine\":3}}", &c) && c == -7.5);
    assert(cds_oil_celsius("{\"oil\": 43}", &c) && c == 43);
    assert(!cds_oil_celsius("{\"temperature\":{\"engine\":97}}", &c));          /* no oil value */
    assert(!cds_oil_celsius("{\"temperature\":{\"oil\":null}}", &c));
    assert(!cds_oil_celsius("{\"temperature\":{\"oil\":255}}", &c));            /* out of range: "not available" */
    assert(!cds_oil_celsius("{\"temperature\":{\"oil\":-48}}", &c));
    assert(!cds_oil_celsius("{\"oilLevel\":50}", &c));                           /* another word starting with oil */
    assert(!cds_oil_celsius("", &c) && !cds_oil_celsius(0, &c));
    /* Used when the engine computer gave nothing, or when the two are within 40 degrees (the cluster's value runs
     * 13 to 24 above the sensor on the 125d); a value in another unit or with an offset is left alone. */
    assert(cds_oil_use(100, 1, 87) && cds_oil_use(43, 1, 19) && cds_oil_use(90, 0, 0));
    assert(!cds_oil_use(149, 1, 101) && !cds_oil_use(20, 1, 95));
    puts("cds oil: ok");
    return 0;
}
