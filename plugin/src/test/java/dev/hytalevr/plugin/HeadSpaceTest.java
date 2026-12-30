package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotEquals;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNull;

import dev.hytalevr.plugin.HeadSpace.Place;
import java.util.List;
import org.junit.jupiter.api.Test;

class HeadSpaceTest {
    private static final double[] EYE = {0.5, 1.6, 0.5};
    /** A wall a third of a block ahead (+x) of the eye. */
    private static final List<double[]> WALL =
            List.of(new double[] {0.85, 0, 0, 1.85, 1, 1}, new double[] {0.85, 1, 0, 1.85, 2, 1});

    private static Place lean(double x, double y, double z, List<double[]> boxes) {
        return HeadSpace.check(EYE, new double[] {x, y, z}, boxes);
    }

    @Test
    void fadesInsideAndTouchingAWall() {
        assertEquals(Place.CLEAR, lean(0.1, 0, 0, WALL));
        assertEquals(Place.NEAR, lean(0.2, 0, 0, WALL));
        assertEquals(Place.BLOCK, lean(0.25, 0, 0, WALL));
        assertEquals(Place.BLOCK, lean(0.8, 0, 0, WALL));
    }

    @Test
    void fadesOutTheOtherSide() {
        assertEquals(Place.BLOCK, lean(2.0, 0, 0, WALL));
        // Half a block thick is still a wall.
        assertEquals(Place.BLOCK, lean(1.2, 0, 0, List.of(new double[] {0.85, 1, 0, 1.35, 2, 1})));
    }

    @Test
    void leaningOverABlockIsClearUntilItsEdge() {
        final List<double[]> low = List.of(new double[] {0.85, 0, 0, 1.85, 1, 1});
        assertEquals(Place.CLEAR, lean(0.8, 0, 0, low));
        assertEquals(Place.CLEAR, lean(0.8, -0.4, 0, low));
        assertEquals(Place.BLOCK, lean(0.8, -0.5, 0, low));
        assertEquals(Place.BLOCK, lean(0.3, -0.7, 0, low));
        // A slab leaves the upper half of its cell open.
        assertEquals(Place.CLEAR, lean(0.8, -0.7, 0, List.of(new double[] {0.85, 0, 0, 1.85, 0.5, 1})));
    }

    @Test
    void lookingAroundACornerIsClear() {
        // The straight line cuts the corner, but the head went around it.
        final List<double[]> corner = List.of(new double[] {0.7, 1, 0.7, 1.7, 2, 1.7});
        assertEquals(Place.CLEAR, HeadSpace.check(new double[] {0.4, 1.6, 0.9}, new double[] {0.55, 0, -0.45}, corner));
    }

    @Test
    void whatYouAreInOrAgainstDoesNotCount() {
        final List<double[]> seat = List.of(new double[] {0, 1, 0, 1, 2, 1});
        assertEquals(Place.CLEAR, lean(0.3, 0, 0, seat));
        // A ceiling just over your head, leaning sideways under it.
        final List<double[]> ceiling = List.of(new double[] {-1, 1.68, -1, 2, 2.68, 2});
        assertEquals(Place.CLEAR, lean(0.3, 0, 0, ceiling));
        assertEquals(Place.BLOCK, lean(0.3, 0.05, 0, ceiling));
        assertEquals(Place.CLEAR, lean(0.5, 0, 0, List.of()));
        assertEquals(Place.CLEAR, lean(0, 0, 0, WALL));
    }

    @Test
    void parsesHead() {
        final HeadMessage head = HeadMessage.parse("HEAD 0.25 -0.3 0.1 0 0 -2");
        assertNotNull(head);
        assertArrayEquals(new double[] {0.25, -0.3, 0.1}, head.offset(), 1e-9);
        assertEquals(-1.0, head.look()[2], 1e-9);
        assertNull(HeadMessage.parse("HEAD 0.25 -0.3 0.1 0 0"));
        assertNull(HeadMessage.parse("HEAD 9 0 0 0 0 -1"));
        assertNull(HeadMessage.parse("HEAD 0 0 0 0 0 0"));
        assertNull(HeadMessage.parse("HEAD 0 NaN 0 0 0 -1"));
        assertNull(HeadMessage.parse("AIM 0 0 0 0 0 -1"));
    }

    @Test
    void remembersAxesWhileLookingDown() {
        final AxisMemory memory = new AxisMemory();
        final double[] client = {0.6, 0, -0.8};
        final double[] server = {0.6, 0, 0.8};
        assertNull(memory.note(client, server));
        assertNull(memory.note(client, server));
        assertEquals(AxisMapping.FLIP_Z, memory.note(client, server));
        assertEquals(AxisMapping.FLIP_Z, memory.note(new double[] {0, -1, 0}, new double[] {0, -1, 0}));
        // The server's look lagging through one quick turn doesn't change it.
        assertEquals(AxisMapping.FLIP_Z, memory.note(client, client));
        assertEquals(AxisMapping.FLIP_Z, memory.note(client, server));
        // Nor does a snap turn over a slow connection, but a wrong first answer doesn't stay for good.
        for (int i = 0; i < 30; i++) assertEquals(AxisMapping.FLIP_Z, memory.note(client, client));
        for (int i = 0; i < 30; i++) memory.note(client, client);
        assertNotEquals(AxisMapping.FLIP_Z, memory.note(client, client));
    }
}
