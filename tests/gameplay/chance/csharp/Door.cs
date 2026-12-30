// Chance parity: what Driver calls.
using Ayana;

public class Door : Behaviour
{
    int times;

    public void OpenDoor(Entity sender)
    {
        times++;
        Engine.Print($"parity: {Name} opens, time {Text.Number(times)}");
    }
}
