package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.List;
import org.junit.jupiter.api.Test;

class HandUseTest {
    private static final double[] EYE = {0.5, 1.6, 0.5};
    /** A closed door two blocks ahead. */
    private static final double[] DOOR = {0, 0, -1.2, 1, 2, -1};

    @Test
    void readsBothHands() {
        final UseMessage use = UseMessage.parse("USE 5 3 0 0 -2 0.1 -0.2 -0.3 0.4 -0.5 -0.6");
        assertNotNull(use);
        assertEquals(5, use.id());
        assertEquals(3, use.hands());
        assertArrayEquals(new double[] {0, 0, -1}, use.look(), 1e-9);
        assertArrayEquals(new double[] {0.1, -0.2, -0.3}, use.left(), 1e-9);
        assertArrayEquals(new double[] {0.4, -0.5, -0.6}, use.right(), 1e-9);
    }

    @Test
    void refusesBrokenLines() {
        assertNull(UseMessage.parse("USE 5 4 0 0 -1 0 0 0 0 0 0"));
        assertNull(UseMessage.parse("USE 5 3 0 0 0 0 0 0 0 0 0"));
        assertNull(UseMessage.parse("USE 5 3 0 0 -1 9 0 0 0 0 0"));
        assertNull(UseMessage.parse("USE 5 3 0 0 -1 0 0 0 0 0"));
        assertNull(UseMessage.parse("USE 5 3 0 0 -1 NaN 0 0 0 0 0"));
    }

    @Test
    void looksAtTheBlockNearTheHand() {
        final double[] palm = {0.9, 1.0, -0.9};
        final double[] look = UseMath.look(EYE, palm, List.of(DOOR), List.of());
        assertNotNull(look);
        assertTrue(look[0] > 0 && look[1] < 0 && look[2] < 0);
        assertTrue(hits(look, DOOR));
    }

    @Test
    void looksPastWhatHidesThatSpot() {
        // A lantern in front of the handle, with the door's middle in the open.
        final double[] palm = {0.95, 0.4, -0.9}, lantern = {0.7, 0.3, -0.8, 1, 0.9, -0.5};
        final double[] look = UseMath.look(EYE, palm, List.of(DOOR), List.of(lantern));
        assertNotNull(look);
        assertTrue(hits(look, DOOR) && !hits(look, lantern));
    }

    @Test
    void doesNotReachThroughAWall() {
        final double[] wall = {-3, 0, -0.6, 4, 3, -0.4};
        assertNull(UseMath.look(EYE, new double[] {0.5, 1, -0.9}, List.of(DOOR), List.of(wall)));
    }

    @Test
    void grassYouStandInDoesNotHideAnything() {
        final double[] grass = {0, 0, 0, 1, 2, 1};
        assertNotNull(UseMath.look(EYE, new double[] {0.5, 1, -0.9}, List.of(DOOR), List.of(grass)));
    }

    private static boolean hits(double[] look, double[] box) {
        return !Double.isNaN(RayMath.rayBoxEntry(EYE[0], EYE[1], EYE[2], look[0], look[1], look[2],
                box[0], box[1], box[2], box[3], box[4], box[5]));
    }
}
