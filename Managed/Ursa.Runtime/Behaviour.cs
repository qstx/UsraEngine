namespace Ursa;

public abstract partial class Behaviour : Component
{
	public virtual void Awake()
	{
	}

	public virtual void OnEnable()
	{
	}

	public virtual void Start()
	{
	}

	public virtual void FixedUpdate()
	{
	}

	public virtual void OnCollisionEnter(Collision collision)
	{
	}

	public virtual void OnCollisionStay(Collision collision)
	{
	}

	public virtual void OnCollisionExit(Collision collision)
	{
	}

	public virtual void OnTriggerEnter(ColliderComponent other)
	{
	}

	public virtual void OnTriggerStay(ColliderComponent other)
	{
	}

	public virtual void OnTriggerExit(ColliderComponent? other)
	{
	}

	public virtual void Update()
	{
	}

	public virtual void LateUpdate()
	{
	}

	public virtual void OnDisable()
	{
	}

	public virtual void OnDestroy()
	{
	}

	public virtual void OnGUI()
	{
	}
}
